// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

// Ports: nothing. See export_runner.h.
#include "cg/app/export_runner.h"

#include "cg/app/machine_output.h"
#include "cg/app/probe.h"
#include "cg/app/snapshot.h"
#include "cg/core/platform/file_ops.h"
#include "cg/geo/geometry_lonlat.h"
#include "cg/region/export_mbtiles.h"
#include "cg/region/export_provider_mbtiles.h"
#include "cg/region/region_process_progress_info.h"
#include "cg/storage/sqlite/sqlite_db.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QUuid>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <span>
#include <stop_token>
#include <thread>

namespace cg::app {

namespace {

struct Tr {
    Q_DECLARE_TR_FUNCTIONS(ExportRunner)
};

constexpr auto kPollStep = std::chrono::seconds(1);

// The .part file and the side files SQLite may have left.
void removePartFiles(const QString& part) {
    for (const char* suffix : {"", "-journal", "-wal", "-shm"}) {
        QFile::remove(part + QLatin1String(suffix));
    }
}

ExportResult failed(const QString& part, ExportOutcome outcome, const QString& error) {
    removePartFiles(part);
    ExportResult r;
    r.outcome = outcome;
    r.error = error;
    return r;
}

// The number of rows of `tiles`, 0 for none.
core::Result<qint64> countTiles(const QString& part) {
    auto db = storage::sqlite::SqliteDb::open(part, storage::sqlite::SqliteDb::OpenMode::ReadOnly);
    if (!db) {
        return std::unexpected(db.error());
    }
    {
        auto stmt = db->prepare("SELECT 1 FROM tiles LIMIT 1");
        if (!stmt) {
            return std::unexpected(stmt.error());
        }
        auto step = stmt->step();
        if (!step) {
            return std::unexpected(step.error());
        }
        if (*step == storage::sqlite::SqliteStmt::StepResult::Done) {
            return qint64{0};
        }
    }
    auto stmt = db->prepare("SELECT count(*) FROM tiles");
    if (!stmt) {
        return std::unexpected(stmt.error());
    }
    auto step = stmt->step();
    if (!step) {
        return std::unexpected(step.error());
    }
    return stmt->columnInt64(0);
}

// The ported exporter writes the centre of the whole band for an area cut at 180 (longitude 0). The centre of
// the file is a point inside the area, in the part that is wider in longitude: the middle of its box, else
// the mean of its corners, else its first corner.
core::Result<void> writeCentreInsideArea(const QString& part, const geo::GeometryLonLatCrossingPolygon& area,
                                         quint8 minZoom) {
    std::shared_ptr<const geo::IGeometryLonLatSinglePolygon> widest;
    for (std::size_t i = 0; i < area.count(); ++i) {
        const auto& candidate = area.item(i);
        const auto size = [](const geo::LonLatRect& r) { return r.right - r.left; };
        if (!widest || size(candidate->bounds()) > size(widest->bounds())) {
            widest = candidate;
        }
    }
    if (!widest) {
        return {};
    }
    const auto inRing = [](std::span<const geo::LonLat> ring, geo::LonLat p) { // even-odd, lon/lat
        bool in = false;
        for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
            if ((ring[i].lat > p.lat) != (ring[j].lat > p.lat) &&
                p.lon < (ring[j].lon - ring[i].lon) * (p.lat - ring[i].lat) / (ring[j].lat - ring[i].lat) +
                            ring[i].lon) {
                in = !in;
            }
        }
        return in;
    };
    const auto inside = [&](geo::LonLat p) {
        if (!inRing(widest->outerBorder()->points(), p)) {
            return false;
        }
        for (std::size_t h = 0; h < widest->holeCount(); ++h) {
            if (inRing(widest->holeBorder(h)->points(), p)) {
                return false;
            }
        }
        return true;
    };
    const auto points = widest->outerBorder()->points();
    geo::LonLat mean{0, 0};
    for (const geo::LonLat& p : points) {
        mean.lon += p.lon / static_cast<double>(points.size());
        mean.lat += p.lat / static_cast<double>(points.size());
    }
    geo::LonLat centre = points.front();
    for (const geo::LonLat& candidate : {widest->bounds().center(), mean}) {
        if (inside(candidate)) {
            centre = candidate;
            break;
        }
    }
    auto db = storage::sqlite::SqliteDb::open(part, storage::sqlite::SqliteDb::OpenMode::ReadWrite);
    if (!db) {
        return std::unexpected(db.error());
    }
    const QByteArray sql = "UPDATE metadata SET value='" + QByteArray::number(centre.lon, 'f', 8) + "," +
                           QByteArray::number(centre.lat, 'f', 8) + "," + QByteArray::number(minZoom) +
                           "' WHERE name='center'";
    const auto done = db->exec(sql);
    if (!done) {
        return std::unexpected(done.error());
    }
    if (*done != 1) { // the exporter wrote one centre row; anything else is a file this code does not know
        return core::fail(core::ErrorCode::IoError,
                          QStringLiteral("the centre of the MBTiles file was not written"));
    }
    return {};
}

} // namespace

ExportResult exportSource(const ResolvedSource& source, const Job& job,
                          const std::shared_ptr<const geo::IGeometryLonLatPolygon>& area, AppContext& app,
                          Console& console, const std::stop_token& termination,
                          const core::platform::DurableFileOps& fileOps) {
    // 1. the parameters of the frame's controls
    region::ExportMbtilesParams params;
    (source.asOverlay ? params.overlay : params.map) = source.map;
    const QString part = source.outFile + QLatin1String(".part");
    params.path = QFileInfo(part).absoluteFilePath(); // The task wants an absolute path
    params.zooms = source.zooms;
    params.name = source.name;
    if (source.snapshot && source.snapshot->time.isValid() &&
        (source.asOverlay || job.name.trimmed().isEmpty())) {
        // The frame time in the default name, so that repeated exports differ; --name wins unchanged. Also
        // for an overlay; --name names the base only (resolveJob), so it never stops an overlay.
        params.name += QStringLiteral(" ") + snapshotTimeText(*source.snapshot);
    }
    params.description = job.description;
    if (params.description.isEmpty() && source.snapshot) {
        // The default description of a snapshot export; legacy leaves it empty
        // (fr_ExportMBTiles.pas:336-338). The apostrophe is removed from a derived text.
        params.description =
            sourceName(*source.map) + QStringLiteral(", snapshot ") + snapshotTimeText(*source.snapshot);
        if (params.description.contains(u'\'')) {
            params.description.remove(u'\'');
            console.warning(Tr::tr("the apostrophe is removed from the description of \"%1\"")
                                .arg(sourceName(*source.map)));
        }
    }
    params.attribution = source.attribution;
    if (job.attribution.trimmed().isEmpty()) {
        // {year} of the default attribution (--attribution stays verbatim); the snapshot's UTC year, else
        // the current one. The apostrophe was removed by resolveJob.
        const bool known = source.snapshot && source.snapshot->time.isValid();
        params.attribution =
            withYear(params.attribution,
                     (known ? source.snapshot->time.toUTC() : QDateTime::currentDateTimeUtc()).date().year());
    }
    params.forceDropTarget = true;
    params.replaceExistingTiles = true;
    params.useXYZScheme = false;
    params.makeTileMillCompatibility = false;

    // 2. a stale file of an earlier run
    removePartFiles(part);

    // 3. u_ExportProviderAbstract.pas:182-202
    const bool records = job.progressMode == ProgressMode::Lines;
    // IMapType::guid(), as the download runner: the test doubles have no ZMP; same text as guidText.
    const QString guid = source.map->guid().toString(QUuid::WithBraces).toUpper();
    if (records) {
        console.progressRecord(phaseRecord(u"export", guid));
    }
    std::stop_source stop;
    auto progress = std::make_shared<region::RegionProcessProgressInfo>(stop.get_token());
    core::Result<void> result;
    {
        std::shared_ptr<region::IRegionProcessTask> task =
            region::ExportProviderMbtiles(app.tileIteratorFactory()).prepareTask(params, area, progress);

        // 4. the worker; this thread polls once a second
        std::mutex mutex;
        std::condition_variable_any wake;
        bool done = false;
        std::jthread worker([&] {
            core::Result<void> r = task->processRegion();
            std::lock_guard lock(mutex);
            result = std::move(r);
            done = true;
            wake.notify_all();
        });
        const auto progressText = [&](int percent) {
            return QStringLiteral("%1  export  %2%").arg(source.name).arg(percent);
        };
        const auto reachedPercent = [&] { return static_cast<int>(progress->processedRatio() * 100); };
        bool stopRequested = false;
        for (;;) {
            bool finishedNow = false;
            {
                std::unique_lock lock(mutex);
                // After the stop request the token is already signalled: a wait on it would return at once.
                finishedNow = stopRequested
                                  ? wake.wait_for(lock, kPollStep, [&] { return done; })
                                  : wake.wait_for(lock, termination, kPollStep, [&] { return done; });
            }
            if (finishedNow) {
                break;
            }
            if (termination.stop_requested() && !stopRequested) {
                stopRequested = true;
                stop.request_stop();
            }
            console.progress(progressText(reachedPercent()));
            if (records) {
                console.progressRecord(
                    exportProgressRecord(guid, static_cast<int>(progress->processedRatio() * 1000)));
            }
        }
        worker.join();
        task.reset(); // flips finished()
        // the task refreshes the ratio every 100 tiles only (u_ExportTaskToMBTiles.pas:266): a finished task
        // is 100 %; a cancel or an error keeps the ratio reached
        console.progress(progressText(result ? 100 : reachedPercent())); // endProgress prints it if dropped
    }
    console.endProgress();

    // 5. the result
    if (!result) {
        if (result.error().code() == core::ErrorCode::Cancelled) {
            return failed(part, ExportOutcome::Interrupted, {});
        }
        return failed(part, ExportOutcome::Failed, result.error().what());
    }

    const auto count = countTiles(part);
    if (!count) {
        return failed(part, ExportOutcome::Failed, count.error().what());
    }
    if (*count == 0) {
        return failed(part, ExportOutcome::Empty,
                      QCoreApplication::translate("cg::app", "no tiles of %1 in the cache for this area")
                          .arg(source.name));
    }

    if (const auto* across = dynamic_cast<const geo::GeometryLonLatCrossingPolygon*>(area.get())) {
        const quint8 minZoom = source.zooms.front();
        if (const auto written = writeCentreInsideArea(part, *across, minZoom); !written) {
            return failed(part, ExportOutcome::Failed, written.error().what());
        }
    }

    // --overwrite must replace the old file and never lose it on a failure. POSIX rename(2) does that
    // atomically; on Windows replaceFile is MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH): it replaces, but
    // is not atomic across a crash. The file is flushed to the storage before the rename.
    if (!job.overwrite && QFileInfo::exists(source.outFile)) {
        return failed(part, ExportOutcome::Failed,
                      QCoreApplication::translate("cg::app", "the file %1 exists").arg(source.outFile));
    }
    // The last connection to the part file is closed: flush it, rename, then sync the directory. A failed
    // flush leaves the old file as it is.
    if (const std::error_code flushed = fileOps.syncFile(part)) {
        if (core::platform::syncNotSupported(flushed)) {
            // the file system cannot sync: the file is renamed as it is
            console.warning(Tr::tr("%1: the file system cannot write the file to the storage; the file is "
                                   "renamed without it")
                                .arg(source.outFile));
        } else {
            return failed(part, ExportOutcome::Failed,
                          QCoreApplication::translate("cg::app", "cannot write %1 to the storage: %2")
                              .arg(part, QString::fromStdString(flushed.message())));
        }
    }
    if (const std::error_code ec = fileOps.replaceFile(part, source.outFile)) {
        return failed(
            part, ExportOutcome::Failed,
            QCoreApplication::translate("cg::app", "cannot rename %1 to %2").arg(part, source.outFile));
    }
    fileOps.syncDirectoryOf(source.outFile);
    ExportResult r;
    r.outcome = ExportOutcome::Written;
    r.tiles = *count;
    r.fileSize = QFileInfo(source.outFile).size();
    if (records) {
        console.progressRecord(exportProgressRecord(guid, 1000));
    }
    return r;
}

} // namespace cg::app

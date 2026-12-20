// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

// Covers: the open region-file map, the per-file mutex and the idle sweep, and the scan. Ports
// u_TileStorageSQLiteList.pas / u_TileStorageSQLiteHelper.pas (file map) and
// u_EnumTileInfoBySQLite.pas / u_TileStorageSQLiteFetcher.pas (scan); no legacy DUnit exists.
#include "cg/storage/codecs/region_tile_name_codec.h"
#include "cg/storage/map_version.h"
#include "cg/storage/sqlite/sqlite_region_pool.h"
#include "cg/storage/sqlite/sqlite_region_scan.h"
#include "cg/storage/tile_info.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>
#include <QtLogging>

#include <gtest/gtest.h>

#include <atomic>
#include <future>
#include <latch>
#include <memory>
#include <mutex>
#include <set>
#include <stop_token>
#include <thread>
#include <vector>

#include "fixture_path.h"

using cg::storage::MapVersionFactory;
using cg::storage::RegionTileNameCodec;
using cg::storage::TileInfo;
using cg::storage::TileInfoType;
using cg::storage::sqlite::SqliteRegionHandler;
using cg::storage::sqlite::SqliteRegionPool;
using cg::storage::sqlite::SqliteRegionSchema;

namespace {

std::shared_ptr<SqliteRegionPool> makePool(const QString& root, bool useVersionFieldInDb = true,
                                           bool logging = false) {
    auto schema = std::make_shared<SqliteRegionSchema>(root, QByteArray("image/jpg"),
                                                       std::make_shared<MapVersionFactory>(), logging);
    return std::make_shared<SqliteRegionPool>(std::move(schema), useVersionFieldInDb,
                                              /*readOnly=*/false);
}

// How many lines of <root>sqlite.log carry `text` (one line per logged failure of an open).
int logLinesWith(const QString& root, const QByteArray& text) {
    QFile log(root + QStringLiteral("sqlite.log"));
    if (!log.open(QIODevice::ReadOnly)) {
        return 0;
    }
    int count = 0;
    for (const QByteArray& line : log.readAll().split('\n')) {
        count += line.contains(text) ? 1 : 0;
    }
    return count;
}

// Removes the folder that stands where the region file belongs as soon as the first failed create is
// logged (the pool logs on the calling thread, between its two attempts).
QString obstacleToRemove; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
void removeObstacleOnOpenFailure(QtMsgType, const QMessageLogContext&, const QString& message) {
    if (message.contains(QStringLiteral("unable to open database file"))) {
        QDir().rmdir(obstacleToRemove);
    }
}

} // namespace

TEST(SqliteRegionPool, TwoThreadsShareOneHandlerAndNeverRunOnItConcurrently) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    const QString path = root + QStringLiteral("z1/0/0/0.0.sqlitedb");

    std::atomic<int> inside{0};
    std::atomic<int> maxInside{0};
    std::mutex seenMutex;
    std::set<const SqliteRegionHandler*> seen;
    const auto worker = [&] {
        for (int i = 0; i < 50; ++i) {
            EXPECT_TRUE(pool->run(path, SqliteRegionPool::EntryKind::Dynamic, true, std::stop_token{},
                                  [&](SqliteRegionHandler& handler) {
                                      const int now = ++inside;
                                      int prev = maxInside.load();
                                      while (prev < now && !maxInside.compare_exchange_weak(prev, now)) {
                                      }
                                      {
                                          const std::lock_guard lock(seenMutex);
                                          seen.insert(&handler);
                                      }
                                      std::this_thread::yield();
                                      --inside;
                                  }));
        }
    };
    std::thread a(worker);
    std::thread b(worker);
    a.join();
    b.join();

    EXPECT_EQ(seen.size(), 1u);
    EXPECT_EQ(maxInside.load(), 1);
}

TEST(SqliteRegionPool, SweepIdleClosesIdleFileButNotOneWhoseMutexIsHeld) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    const QString idlePath = root + QStringLiteral("idle.sqlitedb");
    const QString busyPath = root + QStringLiteral("busy.sqlitedb");
    ASSERT_TRUE(pool->run(idlePath, SqliteRegionPool::EntryKind::Dynamic, true, std::stop_token{},
                          [](SqliteRegionHandler&) {}));
    ASSERT_EQ(pool->entryCountForTest(), 1u);

    std::promise<void> entered;
    std::promise<void> release;
    std::shared_future<void> releaseFuture = release.get_future().share();
    std::thread holder([&] {
        EXPECT_TRUE(pool->run(busyPath, SqliteRegionPool::EntryKind::Dynamic, true, std::stop_token{},
                              [&](SqliteRegionHandler&) {
                                  entered.set_value();
                                  releaseFuture.wait();
                              }));
    });
    entered.get_future().wait();
    ASSERT_EQ(pool->entryCountForTest(), 2u);

    const quint32 later = SqliteRegionPool::currentTickMs() + SqliteRegionPool::kIdleCloseMs + 1000;
    pool->sweepIdle(later);
    EXPECT_EQ(pool->entryCountForTest(), 1u); // idle one closed, the held one kept

    release.set_value();
    holder.join();
    pool->sweepIdle(later);
    EXPECT_EQ(pool->entryCountForTest(), 0u);
}

// The GC tick is gated as legacy's TListenerTTLCheck(Sync, 180 s): a tick after a use only stamps
// the time, the sweep runs once kIdleCloseMs have passed since that stamp with no use. The file is
// idle for longer than the TTL at every tick below, so only the gate can keep it open.
TEST(SqliteRegionPool, GcTickSweepsOnlyAfterTheTtlSinceTheLastObservedUse) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    ASSERT_TRUE(pool->run(root + QStringLiteral("a.sqlitedb"), SqliteRegionPool::EntryKind::Dynamic, true,
                          std::stop_token{}, [](SqliteRegionHandler&) {}));
    constexpr quint32 ttl = SqliteRegionPool::kIdleCloseMs;
    const quint32 stamp = SqliteRegionPool::currentTickMs() + 100000;

    pool->gcTick(stamp);           // use flag set: only stamps
    pool->gcTick(stamp + ttl - 1); // one millisecond short of the TTL: gate closed
    EXPECT_EQ(pool->entryCountForTest(), 1u);
    pool->gcTick(stamp + ttl); // exactly the TTL: Sync runs and closes the file
    EXPECT_EQ(pool->entryCountForTest(), 0u);
}

// The sweep that follows a use re-arms the gate (helper.Sync -> CheckUseTimeUpdated when
// FIsNeedCleanup was set): a file the first sweep had to skip is closed by a later tick without any
// further use of the pool.
TEST(SqliteRegionPool, GcTickGateRearmsAfterASweepThatFollowedAUse) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    const QString path = root + QStringLiteral("a.sqlitedb");
    ASSERT_TRUE(pool->run(path, SqliteRegionPool::EntryKind::Dynamic, true, std::stop_token{},
                          [](SqliteRegionHandler&) {}));
    auto lease = pool->lease(path); // pinned: the first sweep must skip the file
    ASSERT_NE(lease, nullptr);
    constexpr quint32 ttl = SqliteRegionPool::kIdleCloseMs;
    const quint32 stamp = SqliteRegionPool::currentTickMs() + 100000;

    pool->gcTick(stamp);
    pool->gcTick(stamp + ttl); // gate opens, the pinned file stays, the gate re-arms
    EXPECT_EQ(pool->entryCountForTest(), 1u);
    lease.reset(); // no pool call: nothing raises the use flag again
    const quint32 second = stamp + ttl + 1;
    pool->gcTick(second); // the re-armed use flag: stamps
    pool->gcTick(second + ttl - 1);
    EXPECT_EQ(pool->entryCountForTest(), 1u);
    pool->gcTick(second + ttl);
    EXPECT_EQ(pool->entryCountForTest(), 0u);
}

TEST(SqliteRegionPool, ReadOfMissingFileDoesNotCreateIt) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    const QString path = root + QStringLiteral("z1/0/0/0.0.sqlitedb");

    bool called = false;
    EXPECT_FALSE(pool->run(path, SqliteRegionPool::EntryKind::Dynamic, false, std::stop_token{},
                           [&](SqliteRegionHandler&) { called = true; }));
    EXPECT_FALSE(called);
    EXPECT_FALSE(QFileInfo::exists(path));
    EXPECT_FALSE(QFileInfo::exists(root + QStringLiteral("z1")));
}

TEST(SqliteRegionPool, ScanYieldsRepoFixtureTileWithRegionCodecZoom) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    ASSERT_TRUE(QDir().mkpath(root + QStringLiteral("z1/0/0")));
    ASSERT_TRUE(QFile::copy(cgStorageFixture(QStringLiteral("cache/cache_sqlite/map/z1/0/0/0.0.sqlitedb")),
                            root + QStringLiteral("z1/0/0/0.0.sqlitedb")));

    auto pool = makePool(root);
    auto scan = cg::storage::sqlite::makeSqliteRegionScan(pool, root, std::make_shared<RegionTileNameCodec>(),
                                                          /*ignoreTne=*/false);
    TileInfo info;
    cg::geo::PointI tile(-1, -1);
    quint8 zoom = 99;
    ASSERT_TRUE(scan->next(info, tile, zoom));
    EXPECT_EQ(info.type, TileInfoType::Exists);
    EXPECT_EQ(info.size, 1435u);
    EXPECT_EQ(info.data.size(), 1435);
    EXPECT_EQ(tile, cg::geo::PointI(0, 0));
    EXPECT_EQ(zoom, 0); // "z1" -> zoom 0
    EXPECT_FALSE(scan->next(info, tile, zoom));
    EXPECT_FALSE(scan->next(info, tile, zoom));
}

// A legacy defect is NOT reproduced (a deviation from legacy): a non-versioned map issues its SELECT once.
TEST(SqliteRegionPool, ScanOfNonVersionedFileEnds) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    ASSERT_TRUE(QDir().mkpath(root + QStringLiteral("z1/0/0")));
    ASSERT_TRUE(QFile::copy(cgStorageFixture(QStringLiteral("cache/cache_sqlite/map/z1/0/0/0.0.sqlitedb")),
                            root + QStringLiteral("z1/0/0/0.0.sqlitedb")));

    auto pool = makePool(root, /*useVersionFieldInDb=*/false);
    auto scan = cg::storage::sqlite::makeSqliteRegionScan(pool, root, std::make_shared<RegionTileNameCodec>(),
                                                          /*ignoreTne=*/false);
    TileInfo info;
    cg::geo::PointI tile(-1, -1);
    quint8 zoom = 99;
    ASSERT_TRUE(scan->next(info, tile, zoom));
    EXPECT_EQ(tile, cg::geo::PointI(0, 0));
    EXPECT_FALSE(scan->next(info, tile, zoom));
}

// A legacy defect is NOT reproduced (a deviation from legacy): for a z1-z11 file the write that creates
// it initialises the entry, so a read straight after it finds the tile.
TEST(SqliteRegionPool, FixedEntryReadAfterCreatingWriteIsReadable) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    const QString path = root + QStringLiteral("z1/0/0/0.0.sqlitedb");
    const auto fixed = SqliteRegionPool::EntryKind::Fixed;
    const auto noop = [](SqliteRegionHandler&) {};

    EXPECT_TRUE(pool->run(path, fixed, true, std::stop_token{}, noop)); // creates the file
    EXPECT_TRUE(QFileInfo::exists(path));
    EXPECT_NE(pool->lease(path), nullptr); // a scan in between changes nothing
    EXPECT_TRUE(pool->run(path, fixed, false, std::stop_token{}, noop));
}

// The deviation initialises the entry only when the creating write produced a handler: a create that fails
// (non-writable parent folder) leaves it as in legacy, and the next write still creates the file.
TEST(SqliteRegionPool, FixedEntryFailedCreateIsRetriedAndThenReadable) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    const QString folder = root + QStringLiteral("z1/0/0");
    const QString path = folder + QStringLiteral("/0.0.sqlitedb");
    const auto fixed = SqliteRegionPool::EntryKind::Fixed;
    const auto noop = [](SqliteRegionHandler&) {};
    ASSERT_TRUE(QDir().mkpath(folder));
    const auto original = QFile::permissions(folder);
    ASSERT_TRUE(QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    QFile probe(folder + QStringLiteral("/probe"));
    if (probe.open(QIODevice::WriteOnly)) {
        probe.close();
        probe.remove();
        QFile::setPermissions(folder, original);
        GTEST_SKIP() << "the folder stays writable (running as root)";
    }

    EXPECT_FALSE(pool->run(path, fixed, false, std::stop_token{}, noop)); // remembers the absence
    EXPECT_FALSE(pool->run(path, fixed, true, std::stop_token{}, noop));  // the create fails
    EXPECT_FALSE(QFileInfo::exists(path));

    ASSERT_TRUE(QFile::setPermissions(folder, original));
    EXPECT_TRUE(pool->run(path, fixed, true, std::stop_token{}, noop)); // creates the file
    EXPECT_TRUE(QFileInfo::exists(path));
    EXPECT_TRUE(pool->run(path, fixed, false, std::stop_token{}, noop)); // readable at once
}

// A create that fails (a folder stands where the region file belongs) hands its failure text to that write
// only: the file is still absent, so the next read is "no file" without a text, as in legacy
// (u_TileStorageSQLiteHelper.pas:242-248), for a z1-z11 entry and a z12+ one.
TEST(SqliteRegionPool, T0531_ReadAfterAFailedCreateIsAbsentWithoutAnOpenError) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    const auto noop = [](SqliteRegionHandler&) {};
    int zoomFolder = 1;
    for (const auto kind : {SqliteRegionPool::EntryKind::Fixed, SqliteRegionPool::EntryKind::Dynamic}) {
        const QString path = root + QStringLiteral("z%1/0/0/0.0.sqlitedb").arg(zoomFolder++);
        ASSERT_TRUE(QDir().mkpath(path)); // the obstacle

        QString writeError;
        EXPECT_FALSE(pool->run(path, kind, true, std::stop_token{}, noop, &writeError));
        EXPECT_EQ(writeError, QStringLiteral("unable to open database file ( error code: 14)"));

        QString readError = QStringLiteral("untouched");
        EXPECT_FALSE(pool->run(path, kind, false, std::stop_token{}, noop, &readError));
        EXPECT_EQ(readError, QString()) << qPrintable(path);

        // the obstacle gone: the next write creates the file, the read after it finds it
        ASSERT_TRUE(QDir().rmdir(path));
        EXPECT_TRUE(pool->run(path, kind, true, std::stop_token{}, noop));
        EXPECT_TRUE(pool->run(path, kind, false, std::stop_token{}, noop));
    }
}

// The create of a file that does not exist is tried twice, the open of a file that exists once.
TEST(SqliteRegionPool, T0531_FailedCreateIsTriedTwiceAndAFailedOpenOfAnExistingFileOnce) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root, /*useVersionFieldInDb=*/true, /*logging=*/true);
    const auto noop = [](SqliteRegionHandler&) {};
    const auto dynamic = SqliteRegionPool::EntryKind::Dynamic;

    const QString obstacle = root + QStringLiteral("z12/0/0/0.0.sqlitedb");
    ASSERT_TRUE(QDir().mkpath(obstacle));
    EXPECT_FALSE(pool->run(obstacle, dynamic, true, std::stop_token{}, noop));
    EXPECT_EQ(logLinesWith(root, "unable to open database file"), 2);

    const QString damaged = root + QStringLiteral("z12/0/0/1.0.sqlitedb");
    {
        QFile f(damaged);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(4096, 'x'));
    }
    QString openError;
    EXPECT_FALSE(pool->run(damaged, dynamic, true, std::stop_token{}, noop, &openError));
    EXPECT_EQ(openError, QStringLiteral("file is not a database ( error code: 26)"));
    EXPECT_EQ(logLinesWith(root, "file is not a database"), 1);
}

// The second attempt of a create succeeds once the cause of the first failure is gone: the write runs and
// the file exists.
TEST(SqliteRegionPool, T0531_SecondAttemptOfACreateSucceedsWhenTheObstacleIsGone) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root);
    const QString path = root + QStringLiteral("z1/0/0/0.0.sqlitedb");
    ASSERT_TRUE(QDir().mkpath(path)); // the obstacle

    obstacleToRemove = path;
    const QtMessageHandler previous = qInstallMessageHandler(removeObstacleOnOpenFailure);
    bool called = false;
    QString openError = QStringLiteral("untouched");
    const bool ran = pool->run(
        path, SqliteRegionPool::EntryKind::Fixed, true, std::stop_token{},
        [&](SqliteRegionHandler&) { called = true; }, &openError);
    qInstallMessageHandler(previous);

    EXPECT_TRUE(ran);
    EXPECT_TRUE(called);
    EXPECT_EQ(openError, QStringLiteral("untouched"));
    EXPECT_TRUE(QFileInfo(path).isFile());
    EXPECT_TRUE(pool->run(path, SqliteRegionPool::EntryKind::Fixed, false, std::stop_token{},
                          [](SqliteRegionHandler&) {})); // readable at once
}

// The folder of a new region file cannot be made (a file stands where one of its parents belongs): the
// failure text of that write names the folder.
TEST(SqliteRegionPool, T0531_FolderThatCannotBeMadeIsNamedInTheOpenError) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root, /*useVersionFieldInDb=*/true, /*logging=*/true);
    ASSERT_TRUE(QDir().mkpath(root + QStringLiteral("z13/7")));
    {
        QFile f(root + QStringLiteral("z13/7/Город"));
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    }
    const QString folder = QDir(root).absolutePath() + QStringLiteral("/z13/7/Город/3");
    const QString path = folder + QStringLiteral("/1.2.sqlitedb");
    const auto noop = [](SqliteRegionHandler&) {};

    QString openError;
    EXPECT_FALSE(
        pool->run(path, SqliteRegionPool::EntryKind::Dynamic, true, std::stop_token{}, noop, &openError));
    EXPECT_EQ(openError, QStringLiteral("cannot create folder ") + folder);
    EXPECT_EQ(logLinesWith(root, ("cannot create folder " + folder).toUtf8()), 1);
}

// Four threads, released together, each create a different region file under one folder chain that does
// not exist yet (two files in one new folder, two in its new sibling), round after round: every create
// succeeds at its first attempt, so no failed open is logged. Where the folder creation of the platform
// is safe between threads by itself this holds without the pool's folder lock too; it is the Windows build
// in which two unserialised folder creations fail.
TEST(SqliteRegionPool, T0531_ThreadsCreatingFilesUnderOneNewFolderChainAllSucceed) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path() + QStringLiteral("/");
    auto pool = makePool(root, /*useVersionFieldInDb=*/true, /*logging=*/true);
    constexpr int kThreads = 4;
    constexpr int kRounds = 200;

    std::mutex resultMutex;
    int created = 0;
    int called = 0;
    QStringList openErrors;
    for (int round = 0; round < kRounds; ++round) {
        std::latch start(kThreads);
        std::vector<std::jthread> threads;
        for (int i = 0; i < kThreads; ++i) {
            threads.emplace_back([&, round, i] {
                const QString path =
                    root + QStringLiteral("r%1/z12/0/%2/%3.0.sqlitedb").arg(round).arg(i / 2).arg(i % 2);
                bool ranFn = false;
                QString openError;
                start.arrive_and_wait();
                const bool ran = pool->run(
                    path, SqliteRegionPool::EntryKind::Dynamic, true, std::stop_token{},
                    [&](SqliteRegionHandler&) { ranFn = true; }, &openError);
                const std::lock_guard lock(resultMutex);
                created += (ran && QFileInfo(path).isFile()) ? 1 : 0;
                called += ranFn ? 1 : 0;
                if (!openError.isEmpty()) {
                    openErrors.append(openError);
                }
            });
        }
    }

    const std::lock_guard lock(resultMutex);
    EXPECT_EQ(created, kThreads * kRounds);
    EXPECT_EQ(called, kThreads * kRounds);
    EXPECT_EQ(openErrors, QStringList());
    EXPECT_EQ(logLinesWith(root, "\t"), 0); // every logged failure is a line with tab-separated fields
    EXPECT_EQ(pool->entryCountForTest(), static_cast<std::size_t>(kThreads * kRounds));
}

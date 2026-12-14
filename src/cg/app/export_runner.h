// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

#pragma once
// Ports: nothing.
// New code (no legacy unit). Inherits: RegionProcess/u_ExportProviderAbstract.pas:182-202 (call sequence).
//
// One MBTiles export on its own thread into "<file>.part"; the file is renamed to its name only after the
// empty-result check passed and the file is flushed to the storage (a failed flush fails the export). An
// interrupted or failed export deletes the .part file and its SQLite side files. Prints no result line (the
// caller does). With --out-suffix the staged file (outFile + suffix) takes the place of the final
// file in all of this, and the final file is never touched.

#include "cg/app/app_context.h"
#include "cg/app/console.h"
#include "cg/app/job.h"
#include "cg/app/job_checks.h"
#include "cg/core/platform/file_ops.h"
#include "cg/geo/geometry_lonlat.h"

#include <QString>
#include <QtGlobal>

#include <cstdint>
#include <memory>
#include <stop_token>

namespace cg::app {

enum class ExportOutcome : std::uint8_t { Written, Empty, Interrupted, Failed };

struct ExportResult {
    ExportOutcome outcome = ExportOutcome::Failed;
    qint64 tiles = 0;
    qint64 fileSize = 0;
    QString error;
};

[[nodiscard]] ExportResult
exportSource(const ResolvedSource& source, const Job& job,
             const std::shared_ptr<const geo::IGeometryLonLatPolygon>& area, AppContext& app,
             Console& console, const std::stop_token& termination,
             const core::platform::DurableFileOps& fileOps = core::platform::systemFileOps());

} // namespace cg::app

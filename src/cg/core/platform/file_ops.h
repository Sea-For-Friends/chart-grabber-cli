// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

#pragma once
// Ports: nothing (Windows port). Two rename semantics, named for what the caller needs: POSIX rename(2)
// replaces an existing target; the Windows C runtime rename and QFile::rename fail when the target exists.
// A caller must say which behaviour it wants.

#include <QByteArray>
#include <QString>

#include <functional>
#include <system_error>

namespace cg::core::platform {

// Moves `from` to `to`; an existing FILE at `to` is replaced (POSIX rename(2); Windows MoveFileExW with
// MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH, which is not atomic across a crash). The error is empty
// on success.
[[nodiscard]] std::error_code replaceFile(const QString& from, const QString& to);

// Writes the content of the file at `path` to the storage as far as the operating system can promise it:
// fsync on POSIX (F_FULLFYNC on macOS, fsync when that fails), FlushFileBuffers on Windows. The error is
// empty on success.
[[nodiscard]] std::error_code syncFile(const QString& path);

// Writes the directory entries of the directory that holds `path` to the storage (POSIX only; nothing on
// Windows). A file system that cannot sync a directory is not an error: the result is not reported.
void syncDirectoryOf(const QString& path);

// The three steps of a durable replacement, replaceable in tests.
struct DurableFileOps {
    std::function<std::error_code(const QString&)> syncFile;
    std::function<std::error_code(const QString&, const QString&)> replaceFile;
    std::function<void(const QString&)> syncDirectoryOf;
};

// The real operations: syncFile, replaceFile, syncDirectoryOf.
[[nodiscard]] const DurableFileOps& systemFileOps();

// Flushes `from`, replaces `to` with it, then syncs the directory of `to`. A failed flush leaves `from` and
// `to` as they are (the error is the flush error); the rename is not tried.
[[nodiscard]] std::error_code replaceFileDurably(const QString& from, const QString& to,
                                                 const DurableFileOps& ops = systemFileOps());

// Moves `from` to `to`, a file or a directory; fails (false, errno set) when `to` exists on Windows. On POSIX
// it is std::rename, which would replace a file, so callers check that `to` is absent first.
[[nodiscard]] bool renamePath(const QString& from, const QString& to);

// The path of a `file:///...` URL after "file://" has been cut off (net::filePathFromUrl): on Windows "/C:/x"
// becomes "C:/x" (a drive letter, then end or '/'); everything else, and every path on POSIX, is returned as
// it is.
[[nodiscard]] QByteArray nativeFilePathFromUrlPath(const QByteArray& path);

} // namespace cg::core::platform

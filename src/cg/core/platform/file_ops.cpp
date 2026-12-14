// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

#include "cg/core/platform/file_ops.h"

#include "cg/core/platform/native_path.h"

#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstdio>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace cg::core::platform {

std::error_code replaceFile(const QString& from, const QString& to) {
#ifdef _WIN32
    if (::MoveFileExW(reinterpret_cast<const wchar_t*>(from.utf16()),
                      reinterpret_cast<const wchar_t*>(to.utf16()),
                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH) == 0) {
        return {static_cast<int>(::GetLastError()), std::system_category()};
    }
    return {};
#else
    std::error_code ec;
    std::filesystem::rename(nativePath(from), nativePath(to), ec);
    return ec;
#endif
}

std::error_code syncFile(const QString& path) {
#ifdef _WIN32
    const HANDLE h =
        ::CreateFileW(reinterpret_cast<const wchar_t*>(path.utf16()), GENERIC_READ | GENERIC_WRITE,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return {static_cast<int>(::GetLastError()), std::system_category()};
    }
    const bool ok = ::FlushFileBuffers(h) != 0;
    const int err = ok ? 0 : static_cast<int>(::GetLastError());
    ::CloseHandle(h);
    return {err, std::system_category()};
#else
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return {errno, std::generic_category()};
    }
    int rc = -1;
#ifdef __APPLE__
    rc = ::fcntl(fd, F_FULLFSYNC); // fsync alone does not reach the platter on macOS
#endif
    if (rc != 0) {
        do {
            rc = ::fsync(fd);
        } while (rc != 0 && errno == EINTR);
    }
    const int err = rc == 0 ? 0 : errno;
    ::close(fd);
    return {err, std::generic_category()};
#endif
}

void syncDirectoryOf(const QString& path) {
#ifndef _WIN32
    const QByteArray dir = QFile::encodeName(QFileInfo(path).absolutePath());
    const int fd = ::open(dir.constData(), O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        (void)::fsync(fd); // a file system that cannot sync a directory is not a failure
        ::close(fd);
    }
#else
    (void)path;
#endif
}

bool syncNotSupported(const std::error_code& error) {
#ifdef _WIN32
    if (error.category() == std::system_category() && error.value() == ERROR_INVALID_FUNCTION) {
        return true;
    }
#endif
    return error.category() == std::generic_category() &&
           (error.value() == EINVAL || error.value() == ENOTSUP || error.value() == EOPNOTSUPP ||
            error.value() == ENOSYS);
}

const DurableFileOps& systemFileOps() {
    static const DurableFileOps ops{syncFile, replaceFile, syncDirectoryOf};
    return ops;
}

bool renamePath(const QString& from, const QString& to) {
#ifdef _WIN32
    return _wrename(reinterpret_cast<const wchar_t*>(from.utf16()),
                    reinterpret_cast<const wchar_t*>(to.utf16())) == 0;
#else
    return std::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0;
#endif
}

QByteArray nativeFilePathFromUrlPath(const QByteArray& path) {
#ifdef _WIN32
    // file:///C:/x leaves "/C:/x"; the drive letter form needs "C:/x" (these forms were not handled
    // before).
    if (path.size() >= 3 && path.at(0) == '/' && path.at(2) == ':' &&
        ((path.at(1) >= 'A' && path.at(1) <= 'Z') || (path.at(1) >= 'a' && path.at(1) <= 'z')) &&
        (path.size() == 3 || path.at(3) == '/')) {
        return path.mid(1);
    }
#endif
    return path;
}

} // namespace cg::core::platform

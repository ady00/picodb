#pragma once

#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <filesystem>
#include <string>
#include <unistd.h>

// DURABLE FILE WRITES to DISK.
// SHARED POSIX HELPERS CALLED BY TABLEBUILDER/DB CLASSES.

// Writes all n bytes
// write() may write only part of them per call
inline bool write_all(int fd, const char* data, size_t n) {
    size_t done = 0;
    while (done < n) {
        ssize_t w = ::write(fd, data + done, n - done);
        if (w < 0 && errno == EINTR) continue; // interrupted by a signal: retry
        if (w < 0) return false; // other error - caller must retry
        done += static_cast<size_t>(w);
    }
    return true;
}

// Forces everything written to fd onto the disk.
inline bool sync_to_disk(int fd) {
#ifdef F_FULLFSYNC
    if (::fcntl(fd, F_FULLFSYNC) == -1 && ::fsync(fd) == -1) return false; // macOS
#else
    if (::fsync(fd) == -1) return false;
#endif
    return true;
}

// fsyncs the directory containing `path`, so a new file's name survives a crash.
inline bool sync_dir(const std::string& path) {
    std::string dir = std::filesystem::path(path).parent_path().string();
    if (dir.empty()) dir = ".";
    int fd = ::open(dir.c_str(), O_RDONLY);
    if (fd < 0) return false;
    bool ok = sync_to_disk(fd);
    ::close(fd);
    return ok;
}

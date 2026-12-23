#include "wal/log_writer.h"
#include <cerrno>
#include <fcntl.h>
#include <filesystem>
#include <iostream>
#include <unistd.h>

using namespace std;

// Force everything written to fd onto the disk.
static bool sync_to_disk(int fd) {
#ifdef F_FULLFSYNC  
    // macOS: plain fsync stops at the drive; F_FULLFSYNC also flushes the drive's own cache.
    // Some filesystems don't support it, so fall back to fsync. 
    if (::fcntl(fd, F_FULLFSYNC) == -1 && ::fsync(fd) == -1) return false;
#else
    if (::fsync(fd) == -1) return false; // Linux: fsync already reaches the platter
#endif
    return true;
}

LogWriter::LogWriter(string path) {
    fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644); // 0644 = rw-r--r--
    if (fd < 0) {
        cerr << "Fatal: Unable to open WAL." << endl;
        return;
    }

    // Durability for what happened before this writer existed:
    // 1. fsync the file: makes DB::open's truncation (file size is metadata) permanent.
    // 2. fsync the directory: a new file's NAME lives in the directory; without this a
    //    power cut can lose the whole file even though its contents were fsynced.
    string dir = filesystem::path(path).parent_path().string();
    int dfd = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY);
    bool synced = dfd >= 0 && sync_to_disk(fd) && sync_to_disk(dfd);
    if (dfd >= 0) ::close(dfd);
    if (!synced) {
        ::close(fd);
        fd = -1; // ok() now reports false, so DB::open fails
    }
}

bool LogWriter::append(const Record& r) {
    string record = encode_record(r);

    // write() may write only part of the buffer ("short write"), so loop until it's all out
    size_t done = 0;
    while (done < record.size()) {
        ssize_t w = ::write(fd, record.data() + done, record.size() - done);
        if (w < 0 && errno == EINTR) continue; // interrupted by a signal before writing: retry
        if (w < 0) return false; // ERROR (nonzero result), not caused by interrupt
        done += static_cast<size_t>(w);
    }

    return sync_to_disk(fd);
}

bool LogWriter::ok() const {
    return fd >= 0;
}

LogWriter::~LogWriter() {
    if (fd >= 0) ::close(fd); // CLOSE writing to the WAL.
}

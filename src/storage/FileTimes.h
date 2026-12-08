// File modification and change times, which Linux and macOS name differently in struct stat.
#pragma once

#include <ctime>
#include <sys/stat.h>

namespace branch_truce::storage {
[[nodiscard]] inline timespec modificationTime(const struct stat &status)
{
#if defined(__APPLE__)
    return status.st_mtimespec;
#else
    return status.st_mtim;
#endif
}
[[nodiscard]] inline timespec changeTime(const struct stat &status)
{
#if defined(__APPLE__)
    return status.st_ctimespec;
#else
    return status.st_ctim;
#endif
}
// Equal to the nanosecond.
[[nodiscard]] inline bool sameTime(const timespec &a, const timespec &b)
{
    return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
}
} // namespace branch_truce::storage

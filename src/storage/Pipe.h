// Pipes whose ends close on exec, made the same way on Linux and macOS.
#pragma once

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace branch_truce::storage {
enum class PipeMode { Blocking, NonBlocking };

// Opens a pipe into ends: ends[0] reads and ends[1] writes. Both ends close on
// exec, and with PipeMode::NonBlocking neither blocks. False leaves ends
// unchanged, with errno set. Linux sets the flags as it makes the pipe. macOS
// has no pipe2, so this sets them just after. A process that another thread
// forks in that gap keeps both ends.
[[nodiscard]] inline bool openPipe(int *ends, PipeMode mode)
{
#if defined(__linux__)
    return ::pipe2(ends, O_CLOEXEC | (mode == PipeMode::NonBlocking ? O_NONBLOCK : 0)) == 0;
#else
    int made[2]{-1, -1};
    if (::pipe(made) != 0) return false;
    // A new pipe end has no other descriptor or status flags to keep.
    for (const int fd : made) {
        if (::fcntl(fd, F_SETFD, FD_CLOEXEC) != 0
            || (mode == PipeMode::NonBlocking && ::fcntl(fd, F_SETFL, O_NONBLOCK) != 0)) {
            const int error = errno;
            ::close(made[0]);
            ::close(made[1]);
            errno = error;
            return false;
        }
    }
    ends[0] = made[0];
    ends[1] = made[1];
    return true;
#endif
}
} // namespace branch_truce::storage

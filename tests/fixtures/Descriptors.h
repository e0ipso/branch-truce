// Descriptor calls that Linux and macOS spell differently.
#pragma once

#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/param.h>
#endif

namespace test_support {
// The path that descriptor has open, or "" when the system cannot tell.
inline std::string descriptorPath(int descriptor)
{
#if defined(__APPLE__)
    char path[MAXPATHLEN];
    return ::fcntl(descriptor, F_GETPATH, path) == 0 ? std::string(path) : std::string{};
#else
    char path[4096];
    const auto link = "/proc/self/fd/" + std::to_string(descriptor);
    const auto size = ::readlink(link.c_str(), path, sizeof(path));
    return size < 0 ? std::string{} : std::string(path, static_cast<std::size_t>(size));
#endif
}

// send() on a socket that never raises SIGPIPE. Without MSG_NOSIGNAL, SO_NOSIGPIPE does it.
inline ssize_t sendWithoutSignal(int socket, const void *data, std::size_t size, int flags)
{
#if defined(MSG_NOSIGNAL)
    return ::send(socket, data, size, flags | MSG_NOSIGNAL);
#else
    const int on = 1;
    if (::setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on) != 0) return -1;
    return ::send(socket, data, size, flags);
#endif
}

// A connected socket pair whose ends close on exec.
inline bool openSocketPair(int *ends)
{
#if defined(SOCK_CLOEXEC)
    return ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) == 0;
#else
    int made[2]{-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, made) != 0) return false;
    for (const int fd : made) {
        if (::fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) {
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
} // namespace test_support

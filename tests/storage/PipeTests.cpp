// storage::openPipe gives both ends close-on-exec on every platform, and makes them non-blocking only when asked.
#include "TestHarness.h"
#include "storage/Pipe.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

using branch_truce::storage::openPipe;
using branch_truce::storage::PipeMode;

namespace {
// Whether fcntl(fd, command) reports flag.
bool hasFlag(int fd, int command, int flag)
{
    const int flags = ::fcntl(fd, command);
    CHECK(flags >= 0);
    return (static_cast<unsigned>(flags) & static_cast<unsigned>(flag)) != 0;
}

bool closesOnExec(int fd) { return hasFlag(fd, F_GETFD, FD_CLOEXEC); }
bool nonBlocking(int fd) { return hasFlag(fd, F_GETFL, O_NONBLOCK); }

// Closes both ends of a pipe when the case ends.
struct OpenPipe {
    int ends[2]{-1, -1};
    OpenPipe() = default;
    OpenPipe(const OpenPipe &) = delete;
    OpenPipe &operator=(const OpenPipe &) = delete;
    ~OpenPipe()
    {
        for (const int fd : ends)
            if (fd >= 0) ::close(fd);
    }
};

void bothEndsCloseOnExecAndBlockOnlyWhenAsked()
{
    for (const auto mode : {PipeMode::Blocking, PipeMode::NonBlocking}) {
        SCOPE(mode == PipeMode::Blocking ? "blocking" : "non-blocking");
        OpenPipe pipe;
        CHECK(openPipe(pipe.ends, mode));
        for (const int fd : pipe.ends) {
            CHECK(closesOnExec(fd));
            CHECK_EQ(nonBlocking(fd), mode == PipeMode::NonBlocking);
        }
        const char sent = 'x';
        char received = 0;
        CHECK_EQ(::write(pipe.ends[1], &sent, 1), 1);
        CHECK_EQ(::read(pipe.ends[0], &received, 1), 1);
        CHECK_EQ(received, sent);
        if (mode == PipeMode::NonBlocking) {
            CHECK_EQ(::read(pipe.ends[0], &received, 1), -1);
            CHECK(errno == EAGAIN || errno == EWOULDBLOCK);
        }
    }
}

// With one free descriptor the second end cannot open, so the pipe fails as a whole.
void aPipeThatCannotBeMadeLeavesTheEndsAndOpensNothing()
{
    const int lowest = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    CHECK(lowest >= 0 && ::close(lowest) == 0);
    rlimit original{};
    CHECK(::getrlimit(RLIMIT_NOFILE, &original) == 0);
    rlimit tight = original;
    tight.rlim_cur = static_cast<rlim_t>(lowest) + 1;
    CHECK(::setrlimit(RLIMIT_NOFILE, &tight) == 0);
    int ends[2]{-7, -7};
    errno = 0;
    const bool made = openPipe(ends, PipeMode::NonBlocking);
    const int error = errno;
    // The one free descriptor is still free when nothing was left open.
    const int next = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    const bool restored = ::setrlimit(RLIMIT_NOFILE, &original) == 0;
    if (next >= 0) ::close(next);
    if (made) {
        ::close(ends[0]);
        ::close(ends[1]);
    }
    CHECK(restored);
    CHECK(!made);
    CHECK_EQ(error, EMFILE);
    CHECK(ends[0] == -7 && ends[1] == -7);
    CHECK_EQ(next, lowest);
}
} // namespace

int main(int argc, char **argv)
{
    test_support::configure(argc, argv);
    test_support::Suite suite("PipeTests");
    suite.run("both ends close on exec and block only when asked", bothEndsCloseOnExecAndBlockOnlyWhenAsked);
    suite.run("a pipe that cannot be made leaves the ends unchanged and opens nothing",
              aPipeThatCannotBeMadeLeavesTheEndsAndOpensNothing);
    return suite.report();
}

// File descriptors open paths without following links, write whole buffers and replace files atomically.
#include "storage/FileDescriptors.h"

#include <QByteArrayList>
#include <QUuid>
#include <algorithm>
#include <cerrno>
#include <climits>
#include <deque>
#include <fcntl.h>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

namespace branch_truce::storage {
namespace {
#if defined(__APPLE__)
// macOS links /tmp, /var and /etc to /private. Following such a link is as safe as a directory:
// only root can make or change a link that root owns in a directory that only root can write.
constexpr int kMaxSystemLinks = 8;

// The target of name in directory when it is such a link and the target has no ".." segment.
std::optional<QByteArray> systemLinkTarget(int directory, const QByteArray &name)
{
    struct stat link{};
    struct stat parent{};
    if (::fstatat(directory, name.constData(), &link, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISLNK(link.st_mode)
        || link.st_uid != 0 || ::fstat(directory, &parent) != 0 || parent.st_uid != 0
        || (parent.st_mode & static_cast<mode_t>(S_IWGRP | S_IWOTH)) != 0)
        return std::nullopt;
    QByteArray target(PATH_MAX, '\0');
    const auto length = ::readlinkat(directory, name.constData(), target.data(), static_cast<size_t>(target.size()));
    if (length <= 0 || length >= target.size()) return std::nullopt;
    target.truncate(length);
    if (target.split('/').contains("..")) return std::nullopt;
    return target;
}
#endif

void queueParts(std::deque<QByteArray> &pending, const QByteArray &path)
{
    const auto parts = path.split('/');
    for (auto part = parts.crbegin(); part != parts.crend(); ++part)
        if (!part->isEmpty() && *part != ".") pending.push_front(*part);
}
} // namespace

void Descriptor::reset()
{
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

bool Descriptor::close()
{
    const int fd = std::exchange(fd_, -1);
    return fd < 0 || ::close(fd) == 0;
}

OpenedPath openWithoutLinks(const QByteArray &path, OpenTarget target)
{
    const auto parts = path.split('/');
    const auto meaningful = std::count_if(parts.cbegin(), parts.cend(),
                                          [](const QByteArray &part) { return !part.isEmpty() && part != "."; });
    if (path.isEmpty() || path.contains('\0') || meaningful == 0) return {Descriptor{}, OpenFailure::EmptyPath};
    if (parts.contains("..")) return {Descriptor{}, OpenFailure::ParentSegment};
    constexpr int directoryFlags = O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW;
    Descriptor current(::open(path.startsWith('/') ? "/" : ".", directoryFlags));
    if (!current.valid()) return {Descriptor{}, OpenFailure::Unopenable};
    std::deque<QByteArray> pending;
    queueParts(pending, path);
#if defined(__APPLE__)
    int followed = 0;
#endif
    while (!pending.empty()) {
        const auto part = pending.front();
        pending.pop_front();
        const bool last = pending.empty();
        const int access =
            last && target == OpenTarget::RegularFile ? (O_RDONLY | O_NONBLOCK) : (O_RDONLY | O_DIRECTORY);
        Descriptor next(::openat(current.get(), part.constData(), O_CLOEXEC | O_NOFOLLOW | access));
#if defined(__APPLE__)
        if (!next.valid()) {
            if (const auto link = systemLinkTarget(current.get(), part); link && ++followed <= kMaxSystemLinks) {
                if (link->startsWith('/')) {
                    current = Descriptor(::open("/", directoryFlags));
                    if (!current.valid()) return {Descriptor{}, OpenFailure::Unopenable};
                }
                queueParts(pending, *link);
                continue;
            }
        }
#endif
        if (!next.valid()) return {Descriptor{}, OpenFailure::Unopenable};
        current = std::move(next);
    }
    struct stat info{};
    const bool directory = target == OpenTarget::Directory;
    if (::fstat(current.get(), &info) != 0 || (directory ? !S_ISDIR(info.st_mode) : !S_ISREG(info.st_mode)))
        return {Descriptor{}, OpenFailure::WrongType};
    return {std::move(current), OpenFailure::None};
}

bool writeAll(const FileSystem &files, int fd, const QByteArray &bytes)
{
    qsizetype written = 0;
    while (written < bytes.size()) {
        const auto count =
            files.write(fd, bytes.constData() + written, static_cast<std::size_t>(bytes.size() - written));
        if (count < 0 && errno == EINTR) continue;
        if (count == 0) errno = EIO;
        if (count <= 0) return false;
        written += count;
    }
    return true;
}

bool createSynced(const FileSystem &files, int directory, const char *name, const QByteArray &bytes, mode_t mode)
{
    Descriptor file(::openat(directory, name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, mode));
    if (!file.valid()) return false;
    const bool written = writeAll(files, file.get(), bytes) && files.sync(file.get()) == 0;
    if (file.close() && written) return true;
    (void)files.unlink(directory, name, 0);
    return false;
}

bool replaceFile(const FileSystem &files, int directory, const QByteArray &name, const QByteArray &bytes)
{
    struct stat original{};
    if (::fstatat(directory, name.constData(), &original, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(original.st_mode))
        return false;
    // A sibling, so the rename stays on one file system. Git's own temporaries
    // use other names, and the random part keeps two replacements apart.
    const auto temporary =
        "." + name + ".branch-truce-" + QUuid::createUuid().toString(QUuid::Id128).left(12).toLatin1();
    Descriptor file(
        ::openat(directory, temporary.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
    if (!file.valid()) return false;
    const bool written = writeAll(files, file.get(), bytes) && ::fchmod(file.get(), original.st_mode & 07777U) == 0
        && files.sync(file.get()) == 0;
    const bool renamed =
        file.close() && written && files.rename(directory, temporary.constData(), directory, name.constData()) == 0;
    if (!renamed) {
        (void)files.unlink(directory, temporary.constData(), 0);
        return false;
    }
    return files.sync(directory) == 0;
}
} // namespace branch_truce::storage

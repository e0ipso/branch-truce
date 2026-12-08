// The file system calls storage makes whose failures its callers must survive.
#include "FileSystem.h"

#include <QFile>
#include <cstdio>
#include <fcntl.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace branch_truce::storage {
int FileSystem::openAt(int directory, const char *name, int flags, mode_t mode) const
{
    return ::openat(directory, name, flags, mode);
}
int FileSystem::statusAt(int directory, const char *name, struct stat *result, int flags) const
{
    return ::fstatat(directory, name, result, flags);
}
ssize_t FileSystem::readAt(int fd, void *bytes, std::size_t size, off_t offset) const
{
    return ::pread(fd, bytes, size, offset);
}
ssize_t FileSystem::write(int fd, const void *bytes, std::size_t size) const { return ::write(fd, bytes, size); }
int FileSystem::sync(int fd) const { return ::fsync(fd); }
int FileSystem::status(int fd, struct stat *result) const { return ::fstat(fd, result); }
int FileSystem::exchange(int fromDirectory, const char *from, int toDirectory, const char *to) const
{
#if defined(__APPLE__)
    return ::renameatx_np(fromDirectory, from, toDirectory, to, RENAME_SWAP);
#else
    return ::renameat2(fromDirectory, from, toDirectory, to, RENAME_EXCHANGE);
#endif
}
int FileSystem::rename(int fromDirectory, const char *from, int toDirectory, const char *to) const
{
    return ::renameat(fromDirectory, from, toDirectory, to);
}
int FileSystem::unlink(int directory, const char *name, int flags) const { return ::unlinkat(directory, name, flags); }
uid_t FileSystem::effectiveUser() const { return ::geteuid(); }
// Darwin's calls take extra arguments: options, and for get and set a position
// that only the resource fork uses. Both are 0 here; XATTR_NOFOLLOW applies
// only to path calls.
ssize_t FileSystem::listAttributes(int fd, char *names, std::size_t size) const
{
#if defined(__APPLE__)
    return ::flistxattr(fd, names, size, 0);
#else
    return ::flistxattr(fd, names, size);
#endif
}
ssize_t FileSystem::attribute(int fd, const char *name, void *value, std::size_t size) const
{
#if defined(__APPLE__)
    return ::fgetxattr(fd, name, value, size, 0, 0);
#else
    return ::fgetxattr(fd, name, value, size);
#endif
}
int FileSystem::setAttribute(int fd, const char *name, const void *value, std::size_t size) const
{
#if defined(__APPLE__)
    return ::fsetxattr(fd, name, value, size, 0, 0);
#else
    return ::fsetxattr(fd, name, value, size, 0);
#endif
}

std::shared_ptr<const FileSystem> systemFileSystem()
{
    static const auto shared = std::make_shared<const FileSystem>();
    return shared;
}

bool syncDirectory(const FileSystem &files, const QString &path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    const bool synced = files.sync(fd) == 0;
    return ::close(fd) == 0 && synced;
}
} // namespace branch_truce::storage

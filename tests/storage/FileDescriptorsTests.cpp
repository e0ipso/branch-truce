// storage::openWithoutLinks refuses links a user can make, and on macOS follows only the
// root-owned links such as /tmp and /var that no one but root can change.
#include "TestHarness.h"
#include "fixtures/Files.h"
#include "storage/FileDescriptors.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

using branch_truce::storage::OpenFailure;
using branch_truce::storage::OpenTarget;
using branch_truce::storage::openWithoutLinks;

namespace {
void userLinksAreRefusedAnywhereInThePath()
{
    // Under the resolved temporary directory, so no system link is in the way.
    QTemporaryDir root(QFileInfo(QDir::tempPath()).canonicalFilePath() + QStringLiteral("/bt-links-XXXXXX"));
    CHECK(root.isValid());
    CHECK(QDir(root.path()).mkdir(QStringLiteral("real")));
    test_support::writeFile(root.filePath(QStringLiteral("real/file")), "bytes\n");
    CHECK(QFile::link(root.filePath(QStringLiteral("real")), root.filePath(QStringLiteral("alias"))));
    CHECK(QFile::link(root.filePath(QStringLiteral("real/file")), root.filePath(QStringLiteral("real/shortcut"))));
    CHECK(openWithoutLinks(QFile::encodeName(root.filePath(QStringLiteral("real/file"))), OpenTarget::RegularFile)
              .descriptor.valid());
    for (const auto *path : {"alias/file", "real/shortcut", "alias"}) {
        SCOPE(path);
        const auto target = QByteArray(path) == "alias" ? OpenTarget::Directory : OpenTarget::RegularFile;
        const auto opened = openWithoutLinks(QFile::encodeName(root.filePath(QString::fromLatin1(path))), target);
        CHECK(!opened.descriptor.valid());
        CHECK_EQ(opened.failure, OpenFailure::Unopenable);
    }
}

void macOsSystemLinksAreFollowed()
{
#if defined(__APPLE__)
    for (const auto *path : {"/tmp", "/var", "/etc"}) {
        SCOPE(path);
        CHECK(openWithoutLinks(path, OpenTarget::Directory).descriptor.valid());
    }
    CHECK(openWithoutLinks("/etc/hosts", OpenTarget::RegularFile).descriptor.valid());
    // TMPDIR is under /var/folders, which Git uses when mergetool.writeToTemp is set.
    QTemporaryDir unresolved;
    CHECK(unresolved.isValid());
    test_support::writeFile(unresolved.filePath(QStringLiteral("base")), "base\n");
    CHECK(openWithoutLinks(QFile::encodeName(unresolved.filePath(QStringLiteral("base"))), OpenTarget::RegularFile)
              .descriptor.valid());
#else
    test_support::skip("only macOS links system directories to /private");
#endif
}
} // namespace

int main(int argc, char **argv)
{
    test_support::configure(argc, argv);
    test_support::Suite suite("FileDescriptorsTests");
    suite.run("links a user can make are refused anywhere in the path", userLinksAreRefusedAnywhereInThePath);
    suite.run("macOS system links such as /tmp and /var are followed", macOsSystemLinksAreFollowed);
    return suite.report();
}

#pragma once

// The byte order Git writes for working-tree-encoding=UTF-16. Git leaves it to iconv: glibc
// writes little endian with a BOM, macOS's libiconv big endian with a BOM. Cases ask the fixture
// Git, so they expect what the Git under test does rather than what a platform usually does.

#include "TestHarness.h"
#include "fixtures/Files.h"
#include "fixtures/GitRepository.h"

#include <QByteArray>
#include <QString>

namespace conversion_fixtures {

// Whether the fixture Git checks out generic UTF-16 in big endian. Any other output fails the case.
inline bool gitWritesBigEndianUtf16()
{
    static const bool bigEndian = [] {
        test_support::GitRepository repo;
        test_support::writeFile(repo.path(QStringLiteral(".gitattributes")),
                                "probe.txt working-tree-encoding=UTF-16\n");
        const auto object =
            repo.git({QStringLiteral("hash-object"), QStringLiteral("-w"), QStringLiteral("--stdin")}, "s\n").trimmed();
        const auto checkout = repo.git({QStringLiteral("cat-file"), QStringLiteral("--filters"),
                                        QStringLiteral("--path=probe.txt"), QString::fromLatin1(object)});
        if (checkout == QByteArray::fromHex("feff0073000a")) return true;
        CHECK(checkout == QByteArray::fromHex("fffe73000a00"));
        return false;
    }();
    return bigEndian;
}

} // namespace conversion_fixtures

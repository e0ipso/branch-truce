#pragma once

// The offscreen platform's theme names fontconfig's "monospace" as the fixed-width font. Core Text
// has no such family, so on macOS the code panes get the proportional system font and text loses
// its columns. The app runs on the Cocoa platform, whose fixed-width font is the user's fixed-pitch
// font. Menlo is the macOS fixed-pitch family. Call this after the application object exists and
// before a scene loads.
#include <QFont>

namespace test_support {
inline void useMacFixedWidthFont()
{
#ifdef Q_OS_MACOS
    QFont::insertSubstitution(QStringLiteral("monospace"), QStringLiteral("Menlo"));
#endif
}
} // namespace test_support

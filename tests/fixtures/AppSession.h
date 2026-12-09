#pragma once

// Driving an Application the way a window does, for the suites that open real repositories.
//
//   windowConfig(executable)               what main builds for a window from this process's environment.
//   waitOpened(application, what)          runs the event loop until the loader stops opening.
//   openRepository(application, root, ...) asks the loader to open root and waits for it.
//   fileIdOf(path)                         the ID a loaded file gets: its path bytes in hex.
//   loadedFile(application, path)          the loaded file at path; a missing one fails the case.

#include "TestHarness.h"
#include "app/AppPaths.h"
#include "app/Application.h"
#include "fixtures/Await.h"
#include "fixtures/EventLoop.h"
#include "fixtures/GitOnPath.h"

#include <QByteArray>
#include <QString>

#include <string>

namespace test_support {

// What main builds for a window: Git (from PATH unless executable names another), the
// configuration this process's environment selects, a new recovery store and the mergetool
// directory of its XDG_RUNTIME_DIR. Build it once the case's environment is in place.
inline branch_truce::Application::Config windowConfig(const QString &executable = gitOnPath())
{
    return {.git = gitProgramOnPath(executable),
            .recoveryDirectory = branch_truce::newRecoveryDirectory(),
            .mergetoolDirectory = branch_truce::mergetoolSocketDirectory(qgetenv("XDG_RUNTIME_DIR"))};
}

// Opening takes about 0.5 s on an idle host. At load averages of 25 to 36 on 8 cores it averaged
// 2.5 s and some opens took over 10 s, so the wait uses the shared deadline.
inline void waitOpened(branch_truce::Application &application, const std::string &what)
{
    auto *loader = application.loader();
    waitUntil([&] { return !loader->opening() && !application.store()->recording(); },
              [&] { return what + " did not finish opening: " + loader->detail().toStdString(); });
}

// Preview acceptance starts work; readiness authorizes inspection and confirmation.
inline bool previewResult(branch_truce::Application &application, bool accepted)
{
    auto *choices = application.choices();
    waitUntil([&] { return !choices->previewPending(); }, "preview computation did not settle");
    return accepted && choices->previewReady();
}

// The GUI returns request acceptance; tests await its real persistence boundary.
inline bool commandResult(branch_truce::Application &application, bool accepted)
{
    waitUntil([&] { return !application.choices()->previewPending() && !application.store()->recording(); },
              "GUI command did not settle");
    if (!accepted || application.store()->hasPendingRecovery()) return false;
    for (const auto &file : application.store()->files()) {
        const auto aligned = await(application.store()->awaitAlignment(file.id(), file.current().id));
        if (aligned != branch_truce::Transition::Applied && aligned != branch_truce::Transition::NoChange) return false;
    }
    return true;
}

// Opens root as a window would and waits until the loader settles, in any state.
inline void openRepository(branch_truce::Application &application, const QString &root,
                           const QString &preferredFileId = {}, const QString &recoverySession = {})
{
    CHECK(application.loader()->openRepository(root, preferredFileId, recoverySession));
    waitOpened(application, "the repository " + root.toStdString());
}

inline std::string fileIdOf(const QByteArray &path) { return path.toHex().toStdString(); }

inline const branch_truce::FileSession &loadedFile(branch_truce::Application &application,
                                                   const QByteArray &path = "tracked.txt")
{
    const auto *file = application.store()->file(fileIdOf(path));
    if (!file) throw Failure("no loaded file " + path.toStdString());
    return *file;
}

} // namespace test_support

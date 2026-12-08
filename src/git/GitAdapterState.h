// Private Git adapter state tracks each bounded request and its supervised Git process.
#pragma once

// Private to the branch_truce_git library. GitAdapter's sources share the
// adapter state through this header; nothing outside src/git includes it.

#include "GitAdapter.h"
#include "GitOperations.h"
#include "RepositoryDiscovery.h"
#include "core/ResourceLimits.h"

#include <QHash>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>
#include <optional>
#include <sys/stat.h>
#include <vector>

namespace branch_truce::git {
namespace detail {
// Measured Git process-output budget. Every phase starts a fresh counter so
// preflight cannot consume the operation or a later representation.
inline constexpr qsizetype outputLimit = static_cast<qsizetype>(branch_truce::kMaxGitReadBytes);
inline constexpr qsizetype inspectionLimit = qsizetype{1024} * 1024;
inline constexpr int inspectionMs = 5000;
// How long Git may take to exit after SIGTERM, which lets it remove its lock files, before SIGKILL.
inline constexpr int killGraceMs = 500;

bool exactPath(const QString &path);
bool secureExecutable(const QString &path, struct stat &identity);
// Whether nobody but root and user can replace what is in this directory: it belongs to root or
// user, and nobody else may write to it, unless root owns it and it is sticky. adminGroup, set on
// macOS only, is also allowed to write to a root-owned directory: its members can become root.
bool trustedDirectory(const struct stat &directory, uid_t user, std::optional<gid_t> adminGroup);
} // namespace detail

class GitAdapter::State {
public:
    enum class Phase {
        Version,
        Configuration,
        PolicyRoot,
        ObjectDirectory,
        Attributes,
        Hooks,
        Baseline,
        Operation,
        Discovery,
        Inspection,
        CanonicalSize,
        CanonicalObject,
        CanonicalCheckout
    };
    // Process control (GitAdapterProcess.cpp).
    State(GitAdapter *owner, GitProgram selected);
    ~State();
    void signalGroup(int signal);
    void closeLaunchPipe();
    void observeNativeLaunch();
    void launch(Phase next, const QList<QByteArray> &arguments, bool configuration = false,
                const QByteArray &input = {});
    void stop(Outcome outcome, Problem problem);
    void inspectionFailed(Problem failure);
    // Adds problem after the result's own, as the later of the two.
    void addProblem(Problem problem);
    void drain(bool error);
    void inspectMutation();

    // Request lifecycle (GitAdapter.cpp).
    void begin();
    void complete();
    void reject(Problem problem);

    // Configuration and attribute policy (GitAdapterPolicy.cpp).
    bool validIndex(const QByteArray &bytes, bool resolved) const;
    bool checkConfiguration();
    bool checkFilter(const QByteArray &path, const QByteArray &driver);
    bool captureAttributes();
    bool checkFilters();

    // Phase sequence (GitAdapterPhases.cpp). afterProcess runs the checks
    // shared by every phase, then hands the output to the phase's handler.
    void afterProcess(bool normal, int code);
    void afterPolicy();
    void handleVersion();
    void handleConfiguration();
    void handlePolicyRoot();
    void handleObjectDirectory();
    void handleAttributes();
    void handleHooks();
    void handleBaseline();
    void handleOperation();
    void handleDiscovery(int code);
    void handleInspection(bool normal, int code);
    void handleCanonicalSize();
    void handleCanonicalObject();
    void handleCanonicalCheckout();

    GitAdapter *q;
    QProcess process;
    QTimer deadline;
    QTimer escalation;
    // The Git the caller asked for, as given; executable is its canonical path when trusted.
    QString requestedExecutable;
    QString executable;
    GitEnvironment environment;
    int deadlineMs = kGitRequestDeadlineMs;
    std::shared_ptr<GitProcesses> processes;
    QString directory;
    QString originalObjectDirectory;
    struct stat identity{};
    Result result;
    const detail::OperationSpec *spec = nullptr; // The request's operation, set by begin().
    std::unique_ptr<detail::RepositoryDiscovery> discovery;
    std::unique_ptr<QTemporaryDir> temporaryObjects;
    QByteArray phaseOutput;
    QByteArray phaseInput;
    QHash<QByteArray, QByteArray> configuration;
    QList<QByteArray> nativeArguments;
    QList<QByteArray> nativeEnvironment;
    std::vector<char *> nativeArgv;
    std::vector<char *> nativeEnvp;
    QByteArray nativeDirectory;
    int launchPipe[2]{-1, -1};
    Phase phase = Phase::Version;
    qsizetype bytesRead = 0;
    qint64 pid = 0;
    bool executableValid = false;
    bool active = false;
    bool stopping = false;
    bool mutationStarted = false;
    bool nativeLaunchFailed = false;
};
} // namespace branch_truce::git

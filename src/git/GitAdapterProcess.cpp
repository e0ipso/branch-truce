// Process control for GitAdapter: launching Git with a fixed argv and
// environment, reading its bounded output, and stopping its process group.
#include "GitAdapterState.h"
#include "storage/FileTimes.h"
#include "storage/Pipe.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QStringList>
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <grp.h>
#include <optional>
#include <pwd.h>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace branch_truce::git {
namespace {
using detail::exactPath;
using detail::inspectionLimit;
using detail::inspectionMs;
using detail::killGraceMs;
using detail::outputLimit;
using detail::secureExecutable;
using storage::changeTime;
using storage::modificationTime;
using storage::sameTime;
// A larger GIT_CONFIG_COUNT is not taken at all.
constexpr int kMaxConfigEntries = 1024;

QString accountHome()
{
    constexpr std::size_t recordLimit = 1048576;
    std::vector<char> buffer(1024);
    struct passwd user{};
    struct passwd *found = nullptr;
    int error = 0;
    do {
        error = ::getpwuid_r(::geteuid(), &user, buffer.data(), buffer.size(), &found);
        if (error == ERANGE) {
            if (buffer.size() >= recordLimit) return {};
            buffer.resize(buffer.size() * 2);
        }
    } while (error == ERANGE);
    return error == 0 && found ? QFile::decodeName(user.pw_dir) : QString{};
}

[[noreturn]] void failNativeLaunch(int fd, int error)
{
    // The parent distinguishes exec failure from a program that exits 127.
    // Only async-signal-safe calls are allowed after QProcess forks.
    while (::write(fd, &error, sizeof(error)) < 0 && errno == EINTR) {}
    ::_exit(127);
}
bool sameExecutable(const struct stat &a, const struct stat &b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode && a.st_uid == b.st_uid
        && a.st_gid == b.st_gid && a.st_size == b.st_size && sameTime(modificationTime(a), modificationTime(b))
        && sameTime(changeTime(a), changeTime(b));
}
QProcessEnvironment childEnvironment(const GitEnvironment &selected)
{
    QProcessEnvironment env;
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    const auto set = [&env](const QString &name, const QString &value) {
        if (!value.isEmpty()) env.insert(name, value);
    };
    set(QStringLiteral("HOME"), selected.home);
    set(QStringLiteral("XDG_CONFIG_HOME"), selected.configHome);
    set(QStringLiteral("GIT_CONFIG_GLOBAL"), selected.globalConfig);
    set(QStringLiteral("GIT_CONFIG_SYSTEM"), selected.systemConfig);
    set(QStringLiteral("GIT_CONFIG_NOSYSTEM"), selected.noSystem);
    set(QStringLiteral("GIT_CONFIG_PARAMETERS"), selected.parameters);
    if (!selected.entries.isEmpty()) {
        env.insert(QStringLiteral("GIT_CONFIG_COUNT"), QString::number(selected.entries.size()));
        for (qsizetype index = 0; index < selected.entries.size(); ++index) {
            env.insert(QStringLiteral("GIT_CONFIG_KEY_%1").arg(index), selected.entries[index].first);
            env.insert(QStringLiteral("GIT_CONFIG_VALUE_%1").arg(index), selected.entries[index].second);
        }
    }
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    env.insert(QStringLiteral("GCM_INTERACTIVE"), QStringLiteral("never"));
    env.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"), QStringLiteral("0"));
    env.insert(QStringLiteral("GIT_NO_REPLACE_OBJECTS"), QStringLiteral("1"));
    return env;
}
QList<QByteArray> prefix()
{
    return {"--no-pager", "--literal-pathspecs",     "-c", "core.fsmonitor=false", "-c", "core.untrackedCache=false",
            "-c",         "submodule.recurse=false", "-c", "protocol.allow=never", "-c", "credential.helper="};
}
QString quotedAlternate(const QString &path)
{
    // Git parses C-quoted alternate paths, including colons and line breaks.
    QByteArray quoted = "\"";
    for (const auto value : QFile::encodeName(path)) {
        const auto byte = static_cast<unsigned char>(value);
        if (byte == '"' || byte == '\\' || byte == ':' || byte < 0x20 || byte >= 0x7f) {
            quoted += '\\' + QByteArray::number(byte, 8).rightJustified(3, '0');
        } else
            quoted += value;
    }
    return QString::fromLatin1(quoted + '"');
}
} // namespace

GitEnvironment GitEnvironment::from(const QProcessEnvironment &environment)
{
    const auto path = [&environment](const QString &name) {
        const auto value = environment.value(name);
        return value.startsWith(QLatin1Char('/')) && exactPath(value) ? value : QString{};
    };
    GitEnvironment selected;
    selected.home = path(QStringLiteral("HOME"));
    if (selected.home.isEmpty()) selected.home = accountHome();
    selected.configHome = path(QStringLiteral("XDG_CONFIG_HOME"));
    selected.globalConfig = path(QStringLiteral("GIT_CONFIG_GLOBAL"));
    selected.systemConfig = path(QStringLiteral("GIT_CONFIG_SYSTEM"));
    selected.noSystem = environment.value(QStringLiteral("GIT_CONFIG_NOSYSTEM"));
    selected.parameters = environment.value(QStringLiteral("GIT_CONFIG_PARAMETERS"));
    bool number = false;
    const auto count = environment.value(QStringLiteral("GIT_CONFIG_COUNT")).toInt(&number);
    // An entry without its key or value makes the whole list unusable, as it does for Git.
    for (int index = 0; number && count <= kMaxConfigEntries && index < count; ++index) {
        const auto key = QStringLiteral("GIT_CONFIG_KEY_%1").arg(index);
        const auto value = QStringLiteral("GIT_CONFIG_VALUE_%1").arg(index);
        if (!environment.contains(key) || !environment.contains(value)) {
            selected.entries.clear();
            break;
        }
        selected.entries.append({environment.value(key), environment.value(value)});
    }
    return selected;
}
GitEnvironment GitEnvironment::fromProcess() { return from(QProcessEnvironment::systemEnvironment()); }

namespace {
// macOS's admin group, whose members can become root. /Applications, where Xcode and its Git
// live, belongs to root and this group, which may write to it. Other systems have no such group.
std::optional<gid_t> adminGroup()
{
#if defined(__APPLE__)
    static const auto group = []() -> std::optional<gid_t> {
        const auto *entry = ::getgrnam("admin");
        return entry ? std::optional<gid_t>(entry->gr_gid) : std::nullopt;
    }();
    return group;
#else
    return std::nullopt;
#endif
}
} // namespace

bool detail::exactPath(const QString &path)
{
    return !path.contains(QChar::Null) && QFile::decodeName(QFile::encodeName(path)) == path;
}
bool detail::trustedDirectory(const struct stat &directory, uid_t user, std::optional<gid_t> adminGroup)
{
    if (directory.st_uid != 0 && directory.st_uid != user) return false;
    const auto groupWrite = static_cast<mode_t>(S_IWGRP);
    const auto otherWrite = static_cast<mode_t>(S_IWOTH);
    if ((directory.st_mode & (groupWrite | otherWrite)) == 0) return true;
    if (directory.st_uid != 0) return false;
    if ((directory.st_mode & static_cast<mode_t>(S_ISVTX)) != 0) return true;
    return adminGroup && directory.st_gid == *adminGroup && (directory.st_mode & otherWrite) == 0;
}
bool detail::secureExecutable(const QString &path, struct stat &identity)
{
    if (::stat(QFile::encodeName(path).constData(), &identity) != 0 || !S_ISREG(identity.st_mode)
        || (identity.st_mode & (static_cast<mode_t>(S_IWGRP) | static_cast<mode_t>(S_IWOTH))) != 0
        || (identity.st_uid != 0 && identity.st_uid != ::geteuid())
        || ::access(QFile::encodeName(path).constData(), X_OK) != 0) {
        return false;
    }
    auto directory = QFileInfo(path).absolutePath();
    for (;;) {
        struct stat parent{};
        if (::stat(QFile::encodeName(directory).constData(), &parent) != 0
            || !trustedDirectory(parent, ::geteuid(), adminGroup())) {
            return false;
        }
        if (directory == QLatin1String("/")) {
            return true;
        }
        directory = QFileInfo(directory).absolutePath();
    }
}

void GitProcesses::stopAll()
{
    const std::lock_guard lock(mutex_);
    if (!stopping_) stopping_ = QDeadlineTimer(killGraceMs);
    for (const auto group : groups_) ::kill(-static_cast<pid_t>(group), SIGTERM);
}
void GitProcesses::add(qint64 group)
{
    const std::lock_guard lock(mutex_);
    groups_.insert(group);
}
void GitProcesses::remove(qint64 group)
{
    const std::lock_guard lock(mutex_);
    groups_.erase(group);
}
int GitProcesses::graceMs(int normalMs) const
{
    const std::lock_guard lock(mutex_);
    return stopping_ ? static_cast<int>(std::max<qint64>(0, stopping_->remainingTime())) : normalMs;
}

GitAdapter::State::State(GitAdapter *owner, GitProgram selected)
    : q(owner),
      requestedExecutable(selected.executable),
      environment(std::move(selected.environment)),
      deadlineMs(selected.deadlineMs),
      processes(std::move(selected.processes))
{
    if (QDir::isAbsolutePath(selected.executable) && exactPath(selected.executable)) {
        executable = QFileInfo(selected.executable).canonicalFilePath();
        executableValid = !executable.isEmpty() && secureExecutable(executable, identity);
    }
    process.setParent(q);
    deadline.setParent(q);
    escalation.setParent(q);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    deadline.setSingleShot(true);
    escalation.setSingleShot(true);
    QObject::connect(&process, &QProcess::started, q, [this] {
        pid = process.processId();
        if (processes) processes->add(pid);
        observeNativeLaunch();
        if (!nativeLaunchFailed && !phaseInput.isEmpty() && process.write(phaseInput) != phaseInput.size()) {
            stop(Outcome::ProcessFailure, ProblemCode::GitInputNotSent);
        }
        process.closeWriteChannel();
        if (!nativeLaunchFailed && phase == Phase::Operation && spec->flow == detail::Flow::Stage) {
            mutationStarted = true;
            result.mutation = Mutation::Uncertain;
        }
        if (stopping) {
            signalGroup(SIGTERM);
        }
    });
    QObject::connect(&process, &QProcess::readyReadStandardOutput, q, [this] { drain(false); });
    QObject::connect(&process, &QProcess::readyReadStandardError, q, [this] { drain(true); });
    QObject::connect(&process, &QProcess::errorOccurred, q, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            escalation.stop();
            if (!stopping) {
                result.outcome = Outcome::LaunchFailure;
                result.problem = {ProblemCode::GitLaunchFailed, {process.errorString()}};
            }
            afterProcess(false, -1);
        } else if (error != QProcess::Crashed) {
            stop(Outcome::ProcessFailure, {ProblemCode::GitProcessFailed, {process.errorString()}});
        }
    });
    QObject::connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), q,
                     [this](int code, QProcess::ExitStatus status) {
                         drain(false);
                         drain(true);
                         escalation.stop();
                         signalGroup(SIGKILL); // Terminate descendants in our private session.
                         if (processes) processes->remove(pid);
                         pid = 0;
                         afterProcess(status == QProcess::NormalExit, code);
                     });
    QObject::connect(&deadline, &QTimer::timeout, q, [this] {
        if (phase == Phase::Inspection) {
            inspectionFailed(ProblemCode::GitReinspectionTimedOut);
        } else {
            stop(Outcome::TimedOut, {ProblemCode::GitDeadline, {QString::number(deadlineMs / 1000.0)}});
        }
    });
    QObject::connect(&escalation, &QTimer::timeout, q, [this] {
        signalGroup(SIGKILL);
        process.kill();
    });
}
GitAdapter::State::~State()
{
    QObject::disconnect(&process, nullptr, q, nullptr);
    // Git removes its lock files, such as the index.lock of an interrupted
    // `git add`, when SIGTERM stops it. SIGKILL follows only when it has not
    // exited after the grace period, which bounds this wait. Once the owner
    // stopped all its processes, that period is shared and only what is left
    // of it is waited for.
    if (process.state() != QProcess::NotRunning) {
        signalGroup(SIGTERM);
        process.terminate();
        if (!process.waitForFinished(processes ? processes->graceMs(killGraceMs) : killGraceMs)) {
            signalGroup(SIGKILL);
            process.kill();
            process.waitForFinished(killGraceMs);
        }
    }
    signalGroup(SIGKILL); // Descendants left in the private session.
    if (processes && pid > 0) processes->remove(pid);
    closeLaunchPipe();
}
void GitAdapter::State::signalGroup(int signal)
{
    if (pid > 0) {
        ::kill(-static_cast<pid_t>(pid), signal);
    }
}
void GitAdapter::State::closeLaunchPipe()
{
    for (auto &fd : launchPipe) {
        if (fd >= 0) ::close(fd);
        fd = -1;
    }
}
void GitAdapter::State::observeNativeLaunch()
{
    ::close(launchPipe[1]);
    launchPipe[1] = -1;
    int error = 0;
    ssize_t count;
    do {
        count = ::read(launchPipe[0], &error, sizeof(error));
    } while (count < 0 && errno == EINTR);
    closeLaunchPipe();
    if (count == static_cast<ssize_t>(sizeof(error))) {
        nativeLaunchFailed = true;
        if (!stopping) {
            result.outcome = Outcome::LaunchFailure;
            result.problem = {ProblemCode::GitStartFailed,
                              {QString::fromStdString(std::generic_category().message(error))}};
        }
        stopping = true;
    }
}
void GitAdapter::State::launch(Phase next, const QList<QByteArray> &arguments, bool configuration,
                               const QByteArray &input)
{
    // Each phase gets the full measured budget. Preflight must not shrink
    // the operation, canonical blob, or checkout read. Stdout and stderr
    // still share the budget of the phase they belong to.
    bytesRead = 0;
    phase = next;
    phaseOutput.clear();
    phaseInput = input;
    struct stat current{};
    if (!secureExecutable(executable, current) || !sameExecutable(identity, current)) {
        if (next == Phase::Inspection) {
            inspectionFailed(ProblemCode::GitExecutableChangedBeforeReinspection);
            complete();
        } else {
            reject(ProblemCode::GitExecutableChanged);
        }
        return;
    }
    // Inspect effective configuration before overriding helpers for reads.
    nativeArguments = {QFile::encodeName(executable)};
    nativeArguments.append(configuration ? QList<QByteArray>{"--no-pager"} : prefix());
    nativeArguments.append(arguments);
    auto env = childEnvironment(environment);
    if (temporaryObjects
        && (next == Phase::Operation || next == Phase::CanonicalSize || next == Phase::CanonicalObject
            || next == Phase::CanonicalCheckout)) {
        env.insert(QStringLiteral("GIT_OBJECT_DIRECTORY"), temporaryObjects->path());
        env.insert(QStringLiteral("GIT_ALTERNATE_OBJECT_DIRECTORIES"), quotedAlternate(originalObjectDirectory));
    }
    nativeEnvironment.clear();
    for (const auto &entry : env.toStringList()) nativeEnvironment.append(entry.toUtf8());
    nativeArgv.clear();
    nativeEnvp.clear();
    for (auto &argument : nativeArguments) nativeArgv.push_back(argument.data());
    for (auto &entry : nativeEnvironment) nativeEnvp.push_back(entry.data());
    nativeArgv.push_back(nullptr);
    nativeEnvp.push_back(nullptr);
    nativeDirectory = QFile::encodeName(directory);
    nativeLaunchFailed = false;
    closeLaunchPipe();
    if (!storage::openPipe(launchPipe, storage::PipeMode::NonBlocking)) {
        result.outcome = Outcome::LaunchFailure;
        result.problem = ProblemCode::GitLaunchPipe;
        afterProcess(false, -1);
        return;
    }
    // QString arguments cannot round-trip non-UTF-8 filenames. Prepare all
    // byte arrays/pointers in the parent, then exec the fixed argv directly.
    // QProcess still owns channels, child lifetime, signals and deadlines.
    // The CLOEXEC error pipe also works on the Qt 6.6 development floor.
    const auto program = nativeArgv.front();
    const auto argv = nativeArgv.data();
    const auto envp = nativeEnvp.data();
    const auto cwd = nativeDirectory.constData();
    const int readFd = launchPipe[0];
    const int errorFd = launchPipe[1];
    process.setChildProcessModifier([program, argv, envp, cwd, readFd, errorFd] {
        ::close(readFd);
        if (::setsid() == -1 || ::chdir(cwd) != 0) failNativeLaunch(errorFd, errno);
        ::execve(program, argv, envp);
        failNativeLaunch(errorFd, errno);
    });
    // The modifier is the only exec path: it never returns into Qt's own
    // execve, so Qt's argument, directory and environment settings stay unused.
    process.setProgram(executable);
    process.start();
}
void GitAdapter::State::stop(Outcome outcome, Problem problem)
{
    if (stopping) {
        return;
    }
    stopping = true;
    result.outcome = outcome;
    result.problem = std::move(problem);
    signalGroup(SIGTERM);
    if (process.state() != QProcess::NotRunning) {
        process.terminate();
        escalation.start(killGraceMs);
    }
}
void GitAdapter::State::inspectionFailed(Problem failure)
{
    result.mutation = Mutation::Uncertain;
    if (result.outcome == Outcome::Success) {
        result.outcome = Outcome::InspectionFailure;
    }
    addProblem(std::move(failure));
    stopping = true;
    signalGroup(SIGTERM);
    process.terminate();
    if (process.state() != QProcess::NotRunning) {
        escalation.start(killGraceMs);
    }
}
void GitAdapter::State::drain(bool error)
{
    process.setReadChannel(error ? QProcess::StandardError : QProcess::StandardOutput);
    while (process.bytesAvailable() > 0) {
        const auto chunk = process.read(65536);
        if (chunk.isEmpty()) {
            break;
        }
        const auto limit = phase == Phase::Inspection ? inspectionLimit : outputLimit;
        const auto keep = std::min(chunk.size(), std::max(qsizetype{0}, limit - bytesRead));
        if (error) {
            result.standardError.append(chunk.constData(), keep);
        } else {
            phaseOutput.append(chunk.constData(), keep);
        }
        bytesRead += keep;
        if (keep != chunk.size()) {
            result.outputIncomplete = true;
            if (phase == Phase::Inspection) {
                inspectionFailed({ProblemCode::GitReinspectionTooLarge, {QString::number(inspectionLimit)}});
            } else {
                stop(Outcome::OutputLimit, {ProblemCode::GitOutputLimit, {QString::number(limit)}});
            }
        }
    }
}
void GitAdapter::State::inspectMutation()
{
    deadline.start(inspectionMs);
    stopping = false;
    bytesRead = 0; // A separate budget makes reinspection possible after overflow.
    launch(Phase::Inspection, detail::indexArguments(result.request.path));
}
} // namespace branch_truce::git

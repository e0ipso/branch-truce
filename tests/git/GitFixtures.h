#pragma once

// What the Git adapter, conflict classifier and text conversion suites share: a repository with
// one tracked file, scripted stand-ins for Git, merge and rebase histories, and one-request
// drivers for the three services.

#include "TestHarness.h"
#include "fixtures/EventLoop.h"
#include "fixtures/Files.h"
#include "fixtures/GitEnding.h"
#include "fixtures/GitRepository.h"
#include "fixtures/ScriptGate.h"
#include "fixtures/ScriptedGit.h"
#include "git/ConflictClassifier.h"
#include "git/GitAdapter.h"
#include "git/TextConversion.h"

#include <QByteArray>
#include <QDir>
#include <QList>
#include <QString>
#include <QTemporaryDir>

#include <sys/stat.h>
#include <unistd.h>

namespace git_fixture {
using namespace branch_truce::git;
using branch_truce::Problem;
using branch_truce::ProblemCode;
using test_support::ending;
using test_support::readFile;
using test_support::ScriptGate;
using test_support::WhenCreated;
using test_support::writeFile;

// Filenames that a pathspec, an option parser or a UTF-8 decoder would misread.
inline QList<QByteArray> oddPaths()
{
    return {":leading.txt",
            ":(glob)*",
            ":!tracked.txt",
            "[ab].txt",
            "--all",
            "-",
            " space name\twith\nnewline ",
            "quote\"and\\backslash",
            QByteArray::fromHex("636166c3a92e747874"),
            QByteArray("odd-") + char(0xff) + ".txt",
            QByteArray("odd-") + char(0xfe) + ".txt",
            QByteArray("nested/odd-") + char(0xff) + ".txt"};
}

// The oddPaths() that are valid UTF-8, or the ones that are not. Some file systems, such as APFS,
// refuse the second kind.
inline QList<QByteArray> oddPaths(bool validUtf8)
{
    QList<QByteArray> selected;
    for (const auto &name : oddPaths()) {
        if ((QString::fromUtf8(name).toUtf8() == name) == validUtf8) selected.append(name);
    }
    return selected;
}

// A repository on main with tracked.txt staged as "before\n", and a private directory for
// scripted Git executables.
class Repository : public test_support::GitRepository {
public:
    explicit Repository(const QStringList &initArguments = {}) : GitRepository(initArguments)
    {
        CHECK(executables_.isValid());
        writeFile(path("tracked.txt"), "before\n");
        git({"add", "--", "tracked.txt"});
    }
    Request request(Operation operation, const QByteArray &file = {}) const
    {
        return {operation, root(), file, {}, 71, 93};
    }
    // A plain read any Git answers: the staged blob of tracked.txt. The scripted Git runs its
    // operation script for it.
    Request readRequest() const
    {
        auto read = request(Operation::ReadObject);
        read.objectId = git({"rev-parse", ":tracked.txt"}).trimmed();
        return read;
    }
    // Git as the code under test runs it: the fixture's configuration only, never the account's
    // or the system's.
    GitProgram program(const QString &executable = test_support::gitExecutable(),
                       int deadlineMs = kGitRequestDeadlineMs) const
    {
        return {executable, GitEnvironment::from(environment()), deadlineMs};
    }
    QString executables() const { return executables_.path(); }
    // Installs `script` as the private executable git-fixture and returns its path.
    QString executable(const QByteArray &script) const
    {
        const auto selected = executables() + "/git-fixture";
        writeFile(selected, script, true);
        return selected;
    }
    // A scripted Git for the adapter's failure paths. It answers preflight and inspection the way
    // a one-file repository would, runs `operation` for add and cat-file, and exits 97 for
    // anything else. Literal path and index handling is covered against real Git instead.
    QString fakeGit(
        const QByteArray &operation,
        const QByteArray &inspection = "printf '100644 bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb 0\\ttracked.txt\\0'\n",
        const QByteArray &configuration = {},
        const QByteArray &attributes = "printf 'tracked.txt\\0filter\\0unspecified\\0'\n") const
    {
        QByteArray script = R"SH(#!/bin/sh
printf '%s\0' "$@" >> .adapter-argv
while [ "$#" -gt 0 ]; do
    case "$1" in
        --no-pager|--literal-pathspecs) shift ;;
        -c|-C) shift 2 ;;
        *) break ;;
    esac
done
case "$1" in
    --version) printf 'git version fixture\n' ;;
    config)
)SH";
        script += configuration;
        script += R"SH(
        ;;
    rev-parse)
        case "$*" in
            *--git-path*objects*) printf '%s/.git/objects\n' "$PWD" ;;
            *--git-path*hooks*) printf '%s/.git/hooks\n' "$PWD" ;;
            *--show-toplevel*) printf '%s\n' "$PWD" ;;
            *) printf '%s/.git\n' "$PWD" ;;
        esac ;;
    check-attr)
)SH";
        script += attributes;
        script += R"SH(
        ;;
    ls-files)
        if [ -e .after-add ]; then
)SH";
        script += inspection;
        script += R"SH(
        else
            printf '100644 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa 0\ttracked.txt\0'
        fi ;;
    add|cat-file)
)SH";
        script += operation;
        script += "\n;;\n*) exit 97 ;;\nesac\n";
        return executable(script);
    }
    // Removes the worktree and the scripted executables. Returns whether both are gone.
    bool removeAll()
    {
        const auto scripts = executables();
        return remove() && executables_.remove() && !QFileInfo::exists(scripts);
    }

private:
    QTemporaryDir executables_;
};

// The adapter's results, with run() also checking that the result carries the request identity.
class Completion : public test_support::AsyncCompletion<GitAdapter, Result> {
public:
    explicit Completion(GitAdapter &adapter) : AsyncCompletion(adapter, &GitAdapter::finished) {}
    Result run(const Request &request, int deadlineMs = test_support::kRequestDeadlineMs)
    {
        const auto result = AsyncCompletion::run(request, deadlineMs);
        CHECK(result.request.operation == request.operation && result.request.directory == request.directory);
        CHECK(result.request.path == request.path && result.request.objectId == request.objectId);
        CHECK(result.request.sessionGeneration == 71 && result.request.inputRevision == 93);
        return result;
    }
};

// One request through each service, checked against the service contract.
inline Result run(GitAdapter &adapter, const Request &request)
{
    Completion completion(adapter);
    return completion.run(request);
}

inline TextConversionResult run(TextConversion &conversion, const TextConversionRequest &request)
{
    test_support::AsyncCompletion completion(conversion, &TextConversion::finished);
    const auto result = completion.run(request);
    CHECK_EQ(result.request.sessionGeneration, request.sessionGeneration);
    CHECK_EQ(result.request.inputRevision, request.inputRevision);
    return result;
}

inline ConflictClassificationResult run(ConflictClassifier &classifier, const ConflictClassificationRequest &request)
{
    test_support::AsyncCompletion completion(classifier, &ConflictClassifier::finished);
    const auto result = completion.run(request);
    CHECK_EQ(result.request.sessionGeneration, request.sessionGeneration);
    CHECK_EQ(result.request.inputRevision, request.inputRevision);
    return result;
}

inline QByteArray commitFixture(const Repository &repo, const QString &message)
{
    repo.git({"-c", "user.name=Branch Truce Tests", "-c", "user.email=tests@example.invalid", "commit", "--quiet",
              "-am", message});
    return repo.git({"rev-parse", "HEAD"}).trimmed();
}

// Fifty numbered lines with `tenth` as line ten, so a rename keeps enough content to be detected.
inline QByteArray numberedText(const QByteArray &tenth)
{
    QByteArray bytes;
    for (int line = 1; line <= 50; ++line) bytes += (line == 10 ? tenth : QByteArray::number(line)) + '\n';
    return bytes;
}

struct ConflictHistory {
    QByteArray base;
    QByteArray main;
    QByteArray side;
};

struct ConflictContents {
    QByteArray base = "base\n";
    QByteArray main = "main\n";
    QByteArray side = "side\n";
};

// Commits base, then side and main branches that both change tracked.txt, and leaves main
// checked out. With `renamed`, main also renames a.txt to b.txt while side edits a.txt.
inline ConflictHistory conflictHistory(Repository &repo, bool renamed = false, const ConflictContents &contents = {})
{
    repo.git({"config", "user.name", "Branch Truce Tests"});
    repo.git({"config", "user.email", "tests@example.invalid"});
    writeFile(repo.path("tracked.txt"), contents.base);
    if (renamed) {
        writeFile(repo.path("a.txt"), numberedText("10"));
        repo.git({"add", "--", "a.txt"});
    }
    ConflictHistory history;
    history.base = commitFixture(repo, "base");
    repo.git({"checkout", "--quiet", "-b", "side"});
    writeFile(repo.path("tracked.txt"), contents.side);
    if (renamed) writeFile(repo.path("a.txt"), numberedText("side"));
    history.side = commitFixture(repo, "side");
    repo.git({"checkout", "--quiet", "main"});
    writeFile(repo.path("tracked.txt"), contents.main);
    if (renamed) {
        repo.git({"mv", "--", "a.txt", "b.txt"});
        writeFile(repo.path("b.txt"), numberedText("main"));
    }
    history.main = commitFixture(repo, "main");
    return history;
}

// Discovery verified `operation` with the history's commits as its sources.
inline void checkOperationIdentity(const Result &result, const ConflictHistory &history, RepositoryOperation operation,
                                   const QByteArray &currentHead = {}, const QByteArray &earlier = {})
{
    const auto expectedHead = currentHead.isEmpty() ? history.main : currentHead;
    CHECK_EQ(ending(result), Outcome::Success);
    CHECK_EQ(result.exitCode, 0);
    CHECK(result.mutation == Mutation::NotAttempted && !result.outputIncomplete);
    CHECK(result.repository.supported && result.repository.operation == operation);
    CHECK(result.repository.unsupportedPaths.isEmpty() && result.repository.problem.isEmpty());
    CHECK(result.repository.stage2.commitId == expectedHead && result.repository.stage3.commitId == history.side);
    if (expectedHead == history.main) CHECK(result.repository.stage2.name == QStringLiteral("main"));
    CHECK(result.repository.stage3.name == QStringLiteral("side"));
    CHECK(result.repository.baseCommitId == (earlier.isEmpty() ? history.base : earlier));
    CHECK(!result.repository.stage2.label.contains(QString::fromLatin1(expectedHead)));
    CHECK(!result.repository.stage3.label.contains(QString::fromLatin1(history.side)));
    if (operation == RepositoryOperation::Rebase) {
        CHECK(result.repository.stage2.label.startsWith("Current rebased state"));
        CHECK(result.repository.stage3.label.startsWith("Commit being replayed"));
        CHECK(result.repository.headName == "refs/heads/side");
        CHECK(result.repository.originalHead == history.side && result.repository.onto == history.main);
    } else {
        CHECK(result.repository.stage2.label.startsWith("Current checkout"));
        CHECK(result.repository.stage3.label.startsWith("Merged commit"));
        CHECK(result.repository.headName.isEmpty() && result.repository.originalHead.isEmpty()
              && result.repository.onto.isEmpty());
    }
}

// Whether problem, or a problem it wraps, has code and, when given, exactly these arguments.
inline bool hasProblem(const branch_truce::Problem &problem, branch_truce::ProblemCode code,
                       const QStringList &arguments = {})
{
    for (const auto *step = &problem; step != nullptr; step = step->cause.get()) {
        if (step->code == code && (arguments.isEmpty() || step->arguments == arguments)) return true;
    }
    return false;
}

// Discovery reports `reason` for an operation it cannot attribute, keeps the conflicted index
// entries visible and labels no source.
inline void checkUnsupportedDiscovery(Repository &repo, branch_truce::ProblemCode reason,
                                      Outcome outcome = Outcome::InspectionFailure)
{
    const auto before = repo.git({"ls-files", "--unmerged", "-z"});
    GitAdapter adapter(repo.program());
    const auto result = run(adapter, repo.request(Operation::DiscoverRepository));
    CHECK_EQ(ending(result), outcome);
    CHECK(!result.repository.supported);
    CHECK(result.repository.operation == RepositoryOperation::Unsupported);
    CHECK_EQ(result.repository.problem.code, reason);
    CHECK(result.repository.stage2.commitId.isEmpty() && result.repository.stage3.commitId.isEmpty());
    CHECK(result.indexEntries.size() == before.count('\0') && !result.indexEntries.isEmpty());
    CHECK(result.mutation == Mutation::NotAttempted);
    CHECK(repo.git({"ls-files", "--unmerged", "-z"}) == before);
}

inline TextConversionRequest textRequest(const Repository &repo, TextOperation operation, const QByteArray &object)
{
    TextConversionRequest request;
    request.operation = operation;
    request.directory = repo.root();
    request.path = "tracked.txt";
    request.objectId = object;
    request.sessionGeneration = 71;
    request.inputRevision = 93;
    request.stages = {{request.path, "100644", object, 2}, {request.path, "100644", object, 3}};
    return request;
}

// The service left nothing behind that keeps the fixture from being removed.
inline void checkConversionCleanup(Repository &repo) { CHECK(repo.removeAll()); }

} // namespace git_fixture

#pragma once

#include "core/EditingCommands.h"
#include "core/SessionState.h"
#include "fixtures/FixtureGit.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <utility>
#include <vector>

namespace test_support {
inline branch_truce::TextSnapshot choiceText(const std::string &value)
{
    using namespace branch_truce;
    return {value, value, {SnapshotFormat::Encoding::Utf8, false, SnapshotFormat::Newline::Lf, value.ends_with('\n')}};
}

inline branch_truce::FileSession
choiceFile(const std::string &left = "header\nleft first\nleft second\nbridge\nleft later\ntail\n",
           const std::string &right = "header\nright first\nright second\nbridge\nright later\ntail\n",
           const std::optional<std::string> &result = {})
{
    using namespace branch_truce;
    FileSnapshots captured;
    captured.path = "choices.txt";
    captured.resultMode = "100644";
    captured.provenance.sessionId = "23bd2be7-f830-477a-8077-1e15c4725d09";
    captured.provenance.worktreeRoot = "/disposable-worktree";
    captured.provenance.gitDirectory = "/disposable-worktree/.git";
    captured.provenance.stage2CommitId = "left-commit";
    captured.provenance.stage3CommitId = "right-commit";
    captured.stage2 =
        SourceSnapshot{"left-object", "100644", left, choiceText(left), "left-commit", "Current checkout"};
    captured.stage3 =
        SourceSnapshot{"right-object", "100644", right, choiceText(right), "right-commit", "Merged commit"};
    const auto text = result.value_or(left);
    captured.launchResult.text = choiceText(text);
    const auto path = captured.path;
    return FileSession("choices", path, {text, {}, 0}, {.snapshots = std::move(captured), .initializeChoices = true});
}

inline const branch_truce::ChoiceTarget &choiceTarget(const branch_truce::FileSession &file,
                                                      branch_truce::SourceSide side, branch_truce::ChoiceScope scope,
                                                      std::size_t occurrence = 0)
{
    for (const auto &target : file.choices()) {
        if (target.source.side == side && target.scope == scope) {
            if (occurrence == 0) return target;
            --occurrence;
        }
    }
    throw std::runtime_error("fixture has no requested choice scope");
}

// The result Git writes for choiceFile's default sides: each of its two
// sections between conflict markers, with diff3 base sections on request.
inline std::string markedText(bool base = false)
{
    const std::string first = base ? "||||||| base\nbase first\nbase second\n" : "";
    const std::string later = base ? "||||||| base\nbase later\n" : "";
    return "header\n<<<<<<< ours\nleft first\nleft second\n" + first
        + "=======\nright first\nright second\n>>>>>>> theirs\nbridge\n<<<<<<< ours\nleft later\n" + later
        + "=======\nright later\n>>>>>>> theirs\ntail\n";
}

inline branch_truce::FileSession markedFile(bool base = false)
{
    return choiceFile("header\nleft first\nleft second\nbridge\nleft later\ntail\n",
                      "header\nright first\nright second\nbridge\nright later\ntail\n", markedText(base));
}

// The left side has no line where the right side has one, so Git writes an
// empty left region between the conflict markers.
inline branch_truce::FileSession deletionFile()
{
    return choiceFile("header\nbridge\ntail\n", "header\nright first\nbridge\ntail\n",
                      "header\n<<<<<<< ours\n=======\nright first\n>>>>>>> theirs\nbridge\ntail\n");
}

// Both sides change the lines on either side of a line they share, so Git
// writes one block holding two choice sections with `shared` in both sides.
inline std::string splitText()
{
    return "header\n<<<<<<< ours\nleft one\nshared\nleft two\n=======\nright one\nshared\nright two\n"
           ">>>>>>> theirs\ntail\n";
}

inline branch_truce::FileSession splitFile()
{
    return choiceFile("header\nleft one\nshared\nleft two\ntail\n", "header\nright one\nshared\nright two\ntail\n",
                      splitText());
}

// Both sides keep a Markdown heading underlined with exactly seven '=', and
// the file conflicts two lines below it.
inline branch_truce::FileSession headingFile()
{
    return choiceFile("Changes\n=======\nintro\nleft line\ntail\n", "Changes\n=======\nintro\nright line\ntail\n",
                      "Changes\n=======\nintro\n<<<<<<< ours\nleft line\n=======\nright line\n>>>>>>> theirs\ntail\n");
}

// A result Git wrote with merge.conflictStyle=diff3, with the common earlier
// version captured unless `captured` is false.
inline branch_truce::FileSession diff3File(const std::string &left, const std::string &right,
                                           const std::string &earlier, std::string result, bool captured = true)
{
    using namespace branch_truce;
    auto sources = *choiceFile(left, right, result).snapshots();
    if (captured)
        sources.earlier = SourceSnapshot{"earlier-object",    "100644",         earlier,
                                         choiceText(earlier), "earlier-commit", "Common earlier version"};
    return FileSession("choices", sources.path, {std::move(result), {}, 0},
                       {.snapshots = sources, .initializeChoices = true});
}

// The merge.conflictStyle values Git can write a conflict in. Merge writes no
// base region. Zdiff3 also moves lines that both sides share at the edges of a
// conflict out of the block.
enum class ConflictStyle { Merge, Diff3, Zdiff3 };

// The `git merge-file` option that selects `style`, or nothing for Merge.
inline std::optional<std::string> styleOption(ConflictStyle style)
{
    switch (style) {
    case ConflictStyle::Merge: return std::nullopt;
    case ConflictStyle::Diff3: return "--diff3";
    case ConflictStyle::Zdiff3: break;
    }
    return "--zdiff3";
}

// What `git merge-file` writes for three versions in `style`, with the labels a merge gives them.
// It runs the fixture Git without the user's or the system's configuration. Its exit status
// counts the conflicts, so one above 127 or a signal is a failure.
inline std::string gitDiff3(const std::string &left, const std::string &earlier, const std::string &right,
                            ConflictStyle style = ConflictStyle::Diff3, const char *favor = nullptr)
{
    auto pattern = (std::filesystem::temp_directory_path() / "branch-truce-diff3.XXXXXX").string();
    if (!mkdtemp(pattern.data())) throw std::runtime_error("cannot create a directory for git merge-file");
    const std::filesystem::path directory(pattern);
    std::vector<std::string> arguments{fixtureGit(), "merge-file"};
    if (favor)
        arguments.emplace_back(favor);
    else if (const auto option = styleOption(style))
        arguments.push_back(*option);
    for (const auto *argument : {"-p", "-L", "ours", "-L", "base", "-L", "theirs"}) arguments.emplace_back(argument);
    const std::pair<const char *, const std::string *> versions[] = {
        {"left", &left}, {"base", &earlier}, {"right", &right}};
    arguments.reserve(arguments.size() + std::size(versions));
    bool written = true;
    for (const auto &[name, text] : versions) {
        std::ofstream file(directory / name, std::ios::binary);
        file << *text;
        file.close();
        written = written && !file.fail();
        arguments.push_back((directory / name).string());
    }
    std::vector<std::string> environment;
    for (const auto &[name, value] : isolatedGitVariables(directory.string(), "/dev/null")) {
        auto &variable = environment.emplace_back(name);
        variable += '=';
        variable += value;
    }
    const auto merged = written ? readProcess(std::move(arguments), environment) : ProcessOutput{};
    std::filesystem::remove_all(directory);
    if (!merged.diagnostic.empty()) throw std::runtime_error(merged.diagnostic);
    if (!written) throw std::runtime_error("cannot write the versions for git merge-file");
    if (merged.status == -1 || !WIFEXITED(merged.status) || WEXITSTATUS(merged.status) > 127)
        throw std::runtime_error("git merge-file failed");
    if (favor && WEXITSTATUS(merged.status) != 0) throw std::runtime_error("git merge-file did not resolve cleanly");
    return merged.text;
}

// The file whose result is what `git merge-file` writes for three versions in
// `style`, with the common earlier version captured.
inline branch_truce::FileSession diff3File(const std::string &left, const std::string &right,
                                           const std::string &earlier, ConflictStyle style)
{
    return diff3File(left, right, earlier, gitDiff3(left, earlier, right, style));
}

// The common earlier version underlines a heading with exactly seven '='
// inside the hunk both sides change, so Git copies that line into the base
// region of a diff3 block, two lines above its own separator.
inline branch_truce::FileSession underlinedBaseFile(bool captured = true)
{
    return diff3File("intro\nLeft title\n-----------\nleft body\ntail\n",
                     "intro\nRight title\n************\nright body\ntail\n", "intro\nTitle\n=======\nbody\ntail\n",
                     "intro\n<<<<<<< ours\nLeft title\n-----------\nleft body\n||||||| base\nTitle\n=======\nbody\n"
                     "=======\nRight title\n************\nright body\n>>>>>>> theirs\ntail\n",
                     captured);
}

// The common earlier version ends the hunk both sides change with a heading
// underline of exactly seven '=', so Git writes it directly above its own
// separator, and the earlier version's underline could be either line. With
// `deleted`, the right side removes the hunk and its region is empty.
inline branch_truce::FileSession underlineEndedBaseFile(bool captured = true, bool deleted = false)
{
    return diff3File("intro\nLeft\n-----\ntail\n", deleted ? "intro\ntail\n" : "intro\nRight\n*****\ntail\n",
                     "intro\nTitle\n=======\ntail\n",
                     std::string("intro\n<<<<<<< ours\nLeft\n-----\n||||||| base\nTitle\n=======\n=======\n")
                         + (deleted ? "" : "Right\n*****\n") + ">>>>>>> theirs\ntail\n",
                     captured);
}

// The user set the result to the common earlier version before launch, so
// choices change text that matches neither side. By default one conflict
// changes three lines on each side.
inline branch_truce::FileSession
commonVersionFile(const std::string &left = "header\nleft one\nleft two\nleft three\ntail\n",
                  const std::string &right = "header\nright one\nright two\nright three\ntail\n",
                  const std::string &earlier = "header\nbase one\nbase two\nbase three\ntail\n")
{
    using namespace branch_truce;
    auto sources = *choiceFile(left, right).snapshots();
    sources.earlier = SourceSnapshot{"earlier-object",    "100644",         earlier,
                                     choiceText(earlier), "earlier-commit", "Common earlier version"};
    sources.launchResult.text = choiceText(earlier);
    return FileSession("choices", sources.path, {earlier, {}, 0}, {.snapshots = sources, .initializeChoices = true});
}

inline branch_truce::FileSession batchFile()
{
    return commonVersionFile("header\nleft only\nbridge one\nbase right\nbridge two\nleft conflict\ntail\n",
                             "header\nbase left\nbridge one\nright only\nbridge two\nright conflict\ntail\n",
                             "header\nbase left\nbridge one\nbase right\nbridge two\nbase conflict\ntail\n");
}

inline branch_truce::FileSession combinationFile(branch_truce::ChoiceScope scope)
{
    return scope == branch_truce::ChoiceScope::Section ? choiceFile()
                                                       : choiceFile("header\nleft first\nbridge\nleft later\ntail\n",
                                                                    "header\nright first\nbridge\nright later\ntail\n");
}
}

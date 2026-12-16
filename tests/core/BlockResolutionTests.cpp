// Resolving conflict blocks in large files: every block of a lockfile merge,
// one block with many sections, and a proved block beside one that cannot be
// located.
#include "core/EditingAssertions.h"
#include "core/Lockfiles.h"
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace {
// Resolving every block of a generated lockfile merge using theirs matches
// `git merge-file -p --theirs` byte-for-byte.
void everyBlockInAGeneratedLockfileMergeResolvesToGitTheirs()
{
    constexpr std::size_t packages = 450;
    std::mt19937 random(test_support::kLockfileSeed); // NOLINT(bugprone-random-generator-seed)
    std::vector<bool> theirs(packages);
    std::vector<bool> ours(packages);
    for (std::size_t index = 0; index < packages; ++index) {
        theirs[index] = test_support::pick(random, 100) < 15;
        ours[index] = test_support::pick(random, 100) < 15;
    }
    const auto earlier = test_support::lockfile("base", std::vector<bool>(packages));
    const auto left = test_support::lockfile("ours", ours);
    auto right = test_support::lockfile("theirs", theirs);
    for (std::size_t at = 0; (at = right.find("\"2026-", at)) != std::string::npos;) right.replace(at, 6, "\"2027-");
    const auto merged = test_support::gitDiff3(left, earlier, right);
    const auto expected = test_support::gitDiff3(left, earlier, right, test_support::ConflictStyle::Diff3, "--theirs");
    auto file = test_support::diff3File(left, right, earlier, merged);
    CHECK(file.support() == Support::LargeFile);
    CHECK(file.loadLargeFile() == Transition::Applied);
    CHECK(file.support() == Support::Supported && !file.loadFailure());
    std::vector<std::string> targets;
    for (const auto &target : file.choices())
        if (target.source.side == SourceSide::Stage3 && target.scope == ChoiceScope::Section)
            targets.push_back(target.source.contributionId);
    CHECK(!targets.empty());
    for (const auto &id : targets) {
        const auto preview = previewChoice(file, file.current().id, id, ChoiceAction::ResolveUsingSide);
        CHECK(preview.state == Transition::Applied);
        CHECK(applyChoice(file, preview) == Transition::Applied);
    }
    CHECK_EQ(file.conflictCount(), std::size_t{0});
    CHECK_EQ(file.markers().count(), std::size_t{0});
    CHECK(file.current().draft.text == expected);
}

// A large diff3 block with many sections (~1.6 MB draft) rebuilds the block in
// one edit when the final section is decided, so application succeeds after a
// passing preview instead of exceeding the per-command work allowance. Undo,
// redo, anchor relocation, manual edits in accepted sections and missing final
// newlines stay intact.
void aLargeMultiSectionBlockResolvesAfterPreviewAndSupportsUndoAndManualEdits()
{
    std::string base = "base-only\n";
    std::string ours;
    std::string theirs;
    for (int i = 0; i < 20; ++i) {
        const auto common = "common-" + std::to_string(i) + "\n";
        ours += common + "ours-" + std::to_string(i) + "\n";
        theirs += common + "theirs-" + std::to_string(i) + "\n";
    }
    std::string tail;
    tail.reserve(std::size_t{16000} * 100);
    for (int i = 0; i < 16000; ++i) {
        std::string line = "tail-" + std::to_string(i) + "-";
        line.append(99 - line.size(), 'x');
        line += '\n';
        tail += line;
    }
    base += tail;
    ours += tail;
    theirs += tail;
    const auto merged = test_support::gitDiff3(ours, base, theirs);
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3}) {
        auto file = test_support::diff3File(ours, theirs, base, merged);
        CHECK(file.loadLargeFile() == Transition::Applied);
        CHECK_EQ(file.markers().blocks.size(), std::size_t{1});
        const auto sections = file.markerSections();
        CHECK_EQ(sections.size(), std::size_t{1});
        CHECK_EQ(sections.front().sections.size(), std::size_t{20});
        Draft beforeFinal;
        for (std::size_t i = 0; i < sections.front().sections.size(); ++i) {
            const auto *target = file.catalogue().section(sections.front().sections[i], side);
            CHECK(target != nullptr);
            if (i + 1 == sections.front().sections.size()) beforeFinal = file.current().draft;
            const auto preview =
                previewChoice(file, file.current().id, target->source.contributionId, ChoiceAction::ResolveUsingSide);
            CHECK(preview.state == Transition::Applied);
            CHECK(applyChoice(file, preview) == Transition::Applied);
        }
        CHECK(file.conflictCount() == 0 && file.markers().count() == 0);
        const auto &expected = side == SourceSide::Stage2 ? ours : theirs;
        CHECK(file.current().draft.text == expected);
        // Anchors of accepted sections moved onto the rebuilt text.
        const auto *firstAccepted = file.catalogue().section(sections.front().sections.front(), side);
        const auto *firstAnchor = file.correspondence()->anchor(firstAccepted->source.contributionId);
        CHECK(firstAnchor && firstAnchor->state == AnchorState::Mapped && firstAnchor->result
              && slice(file.current().draft.text, *firstAnchor->result)
                  == slice(expected, firstAccepted->source.range));
        // Undo restores the markers and text; redo removes them again.
        const auto resolved = file.current().draft;
        CHECK(file.undo(file.current().id) == Transition::Applied && file.current().draft == beforeFinal);
        CHECK_EQ(file.markers().blocks.size(), std::size_t{1});
        CHECK(file.redo(file.current().id) == Transition::Applied && file.current().draft == resolved);
        CHECK_EQ(file.markers().count(), std::size_t{0});
    }
    // Manual edit in an accepted section survives multi-section rebuild, and a
    // missing final newline on the last kept side stays missing.
    {
        const std::string shortBase = "base-only";
        const std::string shortOurs = "common-0\nours-0\ncommon-1\nours-1";
        const std::string shortTheirs = "common-0\ntheirs-0\ncommon-1\ntheirs-1";
        const auto shortMerged = test_support::gitDiff3(shortOurs, shortBase, shortTheirs);
        auto file = test_support::diff3File(shortOurs, shortTheirs, shortBase, shortMerged);
        const auto sections = file.markerSections();
        CHECK_EQ(sections.size(), std::size_t{1});
        CHECK_EQ(sections.front().sections.size(), std::size_t{2});
        const auto *firstTarget = file.catalogue().section(sections.front().sections[0], SourceSide::Stage2);
        CHECK(firstTarget != nullptr);
        const auto firstPreview =
            previewChoice(file, file.current().id, firstTarget->source.contributionId, ChoiceAction::ResolveUsingSide);
        CHECK(firstPreview.state == Transition::Applied);
        CHECK(applyChoice(file, firstPreview) == Transition::Applied);
        const auto at = file.current().draft.text.find("ours-0") + 6;
        CHECK(file.editResult(file.current().id, {{at, at}, "-hand"}) == Transition::Applied);
        const auto *secondTarget = file.catalogue().section(sections.front().sections[1], SourceSide::Stage2);
        CHECK(secondTarget != nullptr);
        const auto secondPreview =
            previewChoice(file, file.current().id, secondTarget->source.contributionId, ChoiceAction::ResolveUsingSide);
        CHECK(secondPreview.state == Transition::Applied);
        CHECK(applyChoice(file, secondPreview) == Transition::Applied);
        CHECK(file.conflictCount() == 0 && file.markers().count() == 0);
        CHECK(file.current().draft.text == "common-0\nours-0-hand\ncommon-1\nours-1");
        CHECK(!file.current().draft.text.ends_with('\n'));
    }
}

// One block whose region cannot be uniquely located must not abandon the
// proved block or make choices for the thousands of clean changes Git merged
// outside the blocks. Resolving the proved block preserves the unlocated
// block's markers and every cleanly merged change.
void anUnlocatedBlockStillLoadsProvedBlocksAndCleanChanges()
{
    // Just over kLargeFileLines: two lines a change.
    constexpr std::size_t kCleanChanges = kLargeFileLines / 2;
    const auto lineLines = [](std::string_view chars) {
        std::string out;
        for (const char c : chars) {
            out += c;
            out += '\n';
        }
        return out;
    };
    std::string base = lineLines("BBAAABABBBAAAAAAUVWZ");
    std::string ours = lineLines("BBAAABBBBAAAAAUVWZ");
    std::string theirs = lineLines("AAAABXBABAAAABAUVWZ");
    std::string cleanTail;
    for (std::size_t i = 0; i < kCleanChanges; ++i) {
        const auto key = "key" + std::to_string(i) + "\n";
        base += key + "old\n";
        ours += key + "old\n";
        theirs += key + "new\n";
        cleanTail += key + "new\n";
    }
    const auto merged = test_support::gitDiff3(ours, base, theirs);
    auto file = test_support::diff3File(ours, theirs, base, merged);
    CHECK(file.support() == Support::LargeFile);
    CHECK(file.loadLargeFile() == Transition::Applied);
    CHECK(file.support() == Support::Supported && !file.loadFailure());
    CHECK_EQ(file.markers().blocks.size(), std::size_t{2});
    // Choices come from the blocks alone, never one per clean change.
    CHECK(file.choices().size() < kCleanChanges);
    // The second block has proved regions and is tied; resolve it with theirs.
    const auto tied = file.markerSections();
    CHECK_EQ(tied.size(), std::size_t{1});
    const auto *rightTarget = file.catalogue().section(tied.front().sections.front(), SourceSide::Stage3);
    CHECK(rightTarget != nullptr);
    const auto preview =
        previewChoice(file, file.current().id, rightTarget->source.contributionId, ChoiceAction::ResolveUsingSide);
    CHECK(preview.state == Transition::Applied);
    CHECK(applyChoice(file, preview) == Transition::Applied);
    CHECK_EQ(file.markers().blocks.size(), std::size_t{1});
    // The first (unlocated) block and every cleanly merged change stay intact.
    const auto firstBlock = file.markers().blocks.front();
    CHECK(file.current().draft.text.substr(firstBlock.begin.bytes.begin,
                                           firstBlock.end.bytes.end - firstBlock.begin.bytes.begin)
          == merged.substr(firstBlock.begin.bytes.begin, firstBlock.end.bytes.end - firstBlock.begin.bytes.begin));
    CHECK(file.current().draft.text.ends_with("U\nV\nW\nZ\n" + cleanTail));
}
}

int main()
{
    test_support::Suite suite("BlockResolutionTests");
    suite.run("every block in a generated lockfile merge resolves to git theirs",
              everyBlockInAGeneratedLockfileMergeResolvesToGitTheirs);
    suite.run("a large multi-section block resolves after preview and supports undo and manual edits",
              aLargeMultiSectionBlockResolvesAfterPreviewAndSupportsUndoAndManualEdits);
    suite.run("an unlocated block still loads proved blocks and clean changes",
              anUnlocatedBlockStillLoadsProvedBlocksAndCleanChanges);
    return suite.report();
}

// Lockfile-sized merges that `git merge-file` writes for generated upgrades,
// from none to every package changed on one side, and with a block for every
// package.
#include "core/EditingAssertions.h"
#include "core/Lockfiles.h"
#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace {
// About 20,000 lines, the size of a Drupal site's composer.lock.
constexpr std::size_t kPackages = 2000;
// Dense blocks: one block a package.
constexpr std::size_t kDensePackages = 1600;

// The result text between a block's marker lines that holds `side`'s text.
ByteRange sideRegion(const MarkerRange &block, SourceSide side)
{
    if (side == SourceSide::Stage3) return {block.separator.bytes.end, block.end.bytes.begin};
    return {block.begin.bytes.end, block.base ? block.base->bytes.begin : block.separator.bytes.begin};
}

// Lockfile upgrades in which theirs bumps from none to every package and ours
// bumps a few, merged by `git merge-file`. However much Git merged cleanly,
// the file loads, has one conflict per launch block, and every choice maps
// inside a block's region of its own side.
void lockfileUpgradesLoadOneConflictPerBlock()
{
    std::mt19937 random(test_support::kLockfileSeed); // NOLINT(bugprone-random-generator-seed)
    for (const auto percent : {0U, 30U, 70U, 100U}) {
        SCOPE("theirs bumps " + std::to_string(percent) + "% of the packages");
        std::vector<bool> theirs(kPackages);
        for (std::size_t index = 0; index < kPackages; ++index)
            theirs[index] = test_support::pick(random, 100) < percent;
        std::vector<bool> ours(kPackages);
        for (int count = 0; count < 8; ++count) ours[test_support::pick(random, kPackages)] = true;
        const auto earlier = test_support::lockfile("base", std::vector<bool>(kPackages));
        const auto left = test_support::lockfile("ours", ours);
        const auto right = test_support::lockfile("theirs", theirs);
        const auto merged = test_support::gitDiff3(left, earlier, right);
        auto file = test_support::diff3File(left, right, earlier, merged);
        CHECK(file.support() == Support::LargeFile);
        CHECK(file.loadLargeFile() == Transition::Applied);
        CHECK(file.support() == Support::Supported && !file.loadFailure());
        const auto &blocks = file.markers().blocks;
        CHECK(!blocks.empty());
        CHECK_EQ(file.conflictCount(), blocks.size());
        CHECK_EQ(file.markerSections().size(), blocks.size());
        for (const auto &target : file.choices()) {
            const auto found = anchor(file, target.source.contributionId);
            CHECK(found.state == AnchorState::Mapped);
            const auto result = test_support::engaged(found.result);
            CHECK(std::any_of(blocks.begin(), blocks.end(), [&](const MarkerRange &block) {
                return contains(sideRegion(block, target.source.side), result);
            }));
        }
    }
}

// Both sides bump all 1,600 packages, producing 1,601 conflict blocks with a
// realistic lockfile path, session UUID and SHA-1 object IDs. All blocks load
// within the metadata budget and support preview, apply and undo.
void denseConflictBlocksLoadWithRealisticIdsAndResolve()
{
    const std::vector<bool> all(kDensePackages, true);
    const auto earlier = test_support::lockfile("base", std::vector<bool>(kDensePackages));
    const auto left = test_support::lockfile("ours", all);
    auto right = test_support::lockfile("theirs", all);
    for (std::size_t at = 0; (at = right.find("\"2026-", at)) != std::string::npos;) right.replace(at, 6, "\"2027-");
    const auto merged = test_support::gitDiff3(left, earlier, right);
    FileSnapshots sources;
    sources.path = "composer.lock";
    sources.resultMode = "100644";
    sources.provenance.sessionId = "23bd2be7-f830-477a-8077-1e15c4725d09";
    sources.provenance.worktreeRoot = "/disposable-worktree";
    sources.provenance.gitDirectory = "/disposable-worktree/.git";
    sources.provenance.stage2CommitId = std::string(40, 'a');
    sources.provenance.stage3CommitId = std::string(40, 'b');
    sources.earlier = SourceSnapshot{
        std::string(40, '0'),    "100644", earlier, test_support::choiceText(earlier), std::string(40, 'c'),
        "Common earlier version"};
    sources.stage2 = SourceSnapshot{std::string(40, '1'), "100644",          left, test_support::choiceText(left),
                                    std::string(40, 'a'), "Current checkout"};
    sources.stage3 = SourceSnapshot{std::string(40, '2'), "100644",       right, test_support::choiceText(right),
                                    std::string(40, 'b'), "Merged commit"};
    sources.launchResult.text = test_support::choiceText(merged);
    const auto path = sources.path;
    FileSession file("lock", path, {merged, {}, 0}, {.snapshots = std::move(sources), .initializeChoices = true});
    CHECK(file.support() == Support::LargeFile);
    CHECK(file.loadLargeFile() == Transition::Applied);
    CHECK(file.support() == Support::Supported && !file.loadFailure());
    CHECK_EQ(file.markers().blocks.size(), kDensePackages + 1);
    CHECK_EQ(file.conflictCount(), kDensePackages + 1);
    const auto &first = test_support::choiceTarget(file, SourceSide::Stage3, ChoiceScope::Section, 0);
    const auto &last = test_support::choiceTarget(file, SourceSide::Stage3, ChoiceScope::Section, kDensePackages);
    const auto firstPreview =
        previewChoice(file, file.current().id, first.source.contributionId, ChoiceAction::ResolveUsingSide);
    CHECK(firstPreview.state == Transition::Applied);
    CHECK(applyChoice(file, firstPreview) == Transition::Applied);
    CHECK_EQ(file.conflictCount(), kDensePackages);
    const auto lastPreview =
        previewChoice(file, file.current().id, last.source.contributionId, ChoiceAction::ResolveUsingSide);
    CHECK(lastPreview.state == Transition::Applied);
    CHECK(applyChoice(file, lastPreview) == Transition::Applied);
    CHECK_EQ(file.conflictCount(), kDensePackages - 1);
    CHECK(file.undo(file.current().id) == Transition::Applied);
    CHECK_EQ(file.conflictCount(), kDensePackages);
}
}

int main()
{
    test_support::Suite suite("LargeMergeTests");
    suite.run("lockfile upgrades load one conflict per block", lockfileUpgradesLoadOneConflictPerBlock);
    suite.run("dense conflict blocks load with realistic ids and resolve",
              denseConflictBlocksLoadWithRealisticIdsAndResolve);
    return suite.report();
}

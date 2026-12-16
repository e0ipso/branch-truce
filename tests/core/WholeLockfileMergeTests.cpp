// A conflict block that `git merge-file` writes over a whole lockfile, with
// more lines than a side and than 65536.
#include "core/EditingAssertions.h"
#include "core/Lockfiles.h"
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace {
// Theirs reindents the whole lockfile while ours bumps a few packages, so Git
// writes one conflict block over the whole file, with each side's text and the
// earlier text: three times the lines of a side, and more than 65536. The
// block loads with one whole-side choice a side, and either side resolves it.
void aConflictBlockOverAWholeLockfileLoads()
{
    constexpr std::size_t packages = 2400;
    std::mt19937 random(test_support::kLockfileSeed); // NOLINT(bugprone-random-generator-seed)
    std::vector<bool> ours(packages);
    for (int count = 0; count < 8; ++count) ours[test_support::pick(random, packages)] = true;
    const auto earlier = test_support::lockfile("base", std::vector<bool>(packages));
    const auto left = test_support::lockfile("ours", ours);
    const auto right = test_support::tabIndented(test_support::lockfile("theirs", std::vector<bool>(packages)));
    const auto merged = test_support::gitDiff3(left, earlier, right);
    CHECK(lineCount(merged) > 65536);
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3}) {
        SCOPE(side == SourceSide::Stage2 ? "resolved with ours" : "resolved with theirs");
        auto file = test_support::diff3File(left, right, earlier, merged);
        CHECK(file.loadLargeFile() == Transition::Applied);
        CHECK(file.support() == Support::Supported && !file.loadFailure());
        CHECK_EQ(file.markers().blocks.size(), std::size_t{1});
        CHECK_EQ(file.conflictCount(), std::size_t{1});
        CHECK_EQ(file.choices().size(), std::size_t{2});
        for (const auto &target : file.choices()) CHECK_EQ(target.decisions.size(), std::size_t{1});
        CHECK(test_support::choose(file, side, ChoiceAction::ResolveUsingSide) == Transition::Applied);
        CHECK(file.conflictCount() == 0 && file.markers().count() == 0);
        CHECK(file.current().draft.text == (side == SourceSide::Stage2 ? left : right));
    }
}
}

int main()
{
    test_support::Suite suite("WholeLockfileMergeTests");
    suite.run("a conflict block over a whole lockfile loads", aConflictBlockOverAWholeLockfileLoads);
    return suite.report();
}

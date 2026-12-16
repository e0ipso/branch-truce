// Line alignment at its limits: Myers' changed-line cap, and the fallback that
// splits a pair neither exact path can align at lines unique to both texts.
#include "TestHarness.h"
#include "core/Correspondence.h"
#include "core/ExactLineCorrespondence.h"
#include "core/Lockfiles.h"
#include "core/PassageTestText.h"
#include "core/ResourceLimits.h"
#include "core/internal/LineAlignment.h"
#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace branch_truce;

namespace {
void onlyThePartNoPathCanAlignIsAmbiguous()
{
    // 4200 "a" lines and 4200 "b" lines against the same runs swapped, between
    // a unique first and last line. Every optimal alignment skips one run on
    // each side, 8400 changed lines, over Myers' cap, and the band is too wide
    // for the fallback. No line between the edges is unique, so that part is
    // Ambiguous, alone: the first and last lines stay Equal.
    const auto runs = [](const char *first, const char *second) {
        std::string text;
        for (const auto *line : {first, second})
            for (int count = 0; count < 4200; ++count) text += line;
        return text;
    };
    const auto middle = runs("a\n", "b\n");
    const auto swapped = runs("b\n", "a\n");
    const auto source = "first\n" + middle + "last\n";
    const auto result = "first\n" + swapped + "last\n";
    CHECK(!detail::myersPassages(source, result));
    const auto passages = ExactLineCorrespondence{}.compare(source, result);
    CHECK(passages
          == std::vector<Passage>{
              {{0, 6}, {0, 6}, PassageKind::Equal},
              {{6, 6 + middle.size()}, {6, 6 + swapped.size()}, PassageKind::Ambiguous},
              {{6 + middle.size(), source.size()}, {6 + swapped.size(), result.size()}, PassageKind::Equal}});
}

void pairsWhoseLineCountsDifferWidelyAreAdmittedAndAligned()
{
    // 20,000 lines against the same lines followed by 20,000 more. The
    // difference of the line counts is over Myers' cap and the band is too
    // wide, so only the unique-line split aligns the pair. Its admission
    // estimate fits a map's cell budget, so a map aligns this source too.
    const auto kept = uniqueLines("kept line ", 20000);
    const auto added = uniqueLines("added line ", 20000);
    const auto result = kept + added;
    CHECK(ExactLineCorrespondence{}.cost(kept, result) <= kMaxAlignmentCells);
    CHECK(ExactLineCorrespondence{}.compare(kept, result)
          == std::vector<Passage>{{{0, kept.size()}, {0, kept.size()}, PassageKind::Equal},
                                  {{kept.size(), kept.size()}, {kept.size(), result.size()}, PassageKind::ResultOnly}});
}

void myersAlignsUpToItsChangedLineCap()
{
    // 10,240 lines against 10,240 between a shared "head" and "tail": 4096
    // lines only in the source, then 6144 in both, then 4096 only in the
    // result. The 8192 changed lines are exactly the cap, the square root of
    // kMaxAlignmentCells, whatever the texts' length.
    const auto sourceOnly = uniqueLines("source line ", 4096);
    const auto common = uniqueLines("common line ", 6144);
    const auto resultOnly = uniqueLines("result line ", 4096);
    const auto source = "head\n" + sourceOnly + common + "tail\n";
    const auto result = "head\n" + common + resultOnly + "tail\n";
    CHECK(8192UL * 8192UL == kMaxAlignmentCells);
    const auto middle = 5 + sourceOnly.size();
    const std::vector<Passage> expected{
        {{0, 5}, {0, 5}, PassageKind::Equal},
        {{5, middle}, {5, 5}, PassageKind::SourceOnly},
        {{middle, source.size() - 5}, {5, 5 + common.size()}, PassageKind::Equal},
        {{source.size() - 5, source.size() - 5}, {5 + common.size(), result.size() - 5}, PassageKind::ResultOnly},
        {{source.size() - 5, source.size()}, {result.size() - 5, result.size()}, PassageKind::Equal}};
    // The banded fallback is over its limit for this pair, so only Myers
    // aligns it exactly.
    const auto atCap = detail::myersPassages(source, result);
    CHECK(atCap && *atCap == expected);
    CHECK(10242UL * 10242UL > kMaxAlignmentCells);
    // Without the last common line in the result, that line is changed too.
    // That makes 8193 changed lines, one over the cap. The search above went
    // as deep and then traced both paths, so Myers' work budget is not what
    // stops this one. The banded fallback's 10,242 by 10,241 cells are still
    // over its limit, so the pair splits at the lines unique to both texts:
    // "head", the 6143 common lines and "tail".
    const auto kept = uniqueLines("common line ", 6143);
    const auto shorter = "head\n" + kept + resultOnly + "tail\n";
    CHECK(!detail::myersPassages(source, shorter));
    CHECK(10242UL * 10241UL > kMaxAlignmentCells);
    const auto lastCommon = middle + kept.size();
    CHECK(ExactLineCorrespondence{}.compare(source, shorter)
          == std::vector<Passage>{
              {{0, 5}, {0, 5}, PassageKind::Equal},
              {{5, middle}, {5, 5}, PassageKind::SourceOnly},
              {{middle, lastCommon}, {5, 5 + kept.size()}, PassageKind::Equal},
              {{lastCommon, source.size() - 5}, {5 + kept.size(), shorter.size() - 5}, PassageKind::Changed},
              {{source.size() - 5, source.size()}, {shorter.size() - 5, shorter.size()}, PassageKind::Equal}});
}
// 600 "a" lines, each followed by "b", against the same with "c" in place of
// "b". No line in it is unique, and the 1200 changed lines are within Myers'
// cap, so Myers aligns it with 3 to 4 million units of work.
std::string alternating(const char *second)
{
    std::string text;
    for (int count = 0; count < 600; ++count) text += std::string("a\n") + second;
    return text;
}

std::size_t ambiguousPassages(const std::vector<Passage> &passages)
{
    return static_cast<std::size_t>(std::ranges::count(passages, PassageKind::Ambiguous, &Passage::kind));
}

void thePartsOfASplitShareItsWork()
{
    // The parts between unique lines share the split's work, so a compare
    // does not grow by one exact alignment for each part. Five million units
    // align one such part but not two, and no band updates are left to fall
    // back on.
    const auto part = alternating("b\n");
    const auto changed = alternating("c\n");
    const auto onePart = std::pair{"first\n" + part + "last\n", "first\n" + changed + "last\n"};
    const auto source = "first\n" + part + "middle\n" + part + "last\n";
    const auto result = "first\n" + changed + "middle\n" + changed + "last\n";
    constexpr std::uint64_t kWork = 5'000'000;
    CHECK_EQ(ambiguousPassages(detail::splitPassages(onePart.first, onePart.second, kWork, 0)), 0UL);
    const auto split = detail::splitPassages(source, result, kWork, 0);
    CHECK_EQ(ambiguousPassages(split), 1UL);
    // The first part spent the work, so the second one is Ambiguous.
    const auto second = source.find("middle\n") + 7;
    CHECK(split.size() >= 2 && split[split.size() - 2].kind == PassageKind::Ambiguous
          && split[split.size() - 2].source == ByteRange{second, source.size() - 5});
    // The limits compare() gives a split align both parts.
    CHECK_EQ(ambiguousPassages(detail::splitPassages(source, result, 2 * std::uint64_t{kMaxAlignmentCells}, 0)), 0UL);
}
void thePartsOfASplitShareTheirBandBudget()
{
    // With zero Myers work, the banded Hirschberg fallback aligns each part.
    // A 1200-line part has band cost 1200 * 1200 = 1,440,000 cells, so one
    // part's budget aligns the first part and leaves the second Ambiguous,
    // while twice that budget aligns both.
    const auto part = alternating("b\n");
    const auto changed = alternating("c\n");
    const auto onePart = std::pair{"first\n" + part + "last\n", "first\n" + changed + "last\n"};
    const auto source = "first\n" + part + "middle\n" + part + "last\n";
    const auto result = "first\n" + changed + "middle\n" + changed + "last\n";
    constexpr std::uint64_t kOnePartCells = 1200UL * 1200UL;
    CHECK_EQ(ambiguousPassages(detail::splitPassages(onePart.first, onePart.second, 0, kOnePartCells)), 0UL);
    const auto split = detail::splitPassages(source, result, 0, kOnePartCells);
    CHECK_EQ(ambiguousPassages(split), 1UL);
    const auto second = source.find("middle\n") + 7;
    CHECK(split.size() >= 2 && split[split.size() - 2].kind == PassageKind::Ambiguous
          && split[split.size() - 2].source == ByteRange{second, source.size() - 5});
    CHECK_EQ(ambiguousPassages(detail::splitPassages(source, result, 0, 2 * kOnePartCells)), 0UL);
}

void swappedUniqueLinesOverExactLimitsStayAmbiguous()
{
    // 9000 "a" lines followed by X, Y against 9000 "b" lines followed by Y, X.
    // Neither exact path aligns the pair, and matching X or Y alone gives two
    // equally long increasing runs of unique lines. The split must not break
    // that tie arbitrarily, leaving the whole pair Ambiguous.
    std::string source;
    std::string result;
    source.reserve(9000 * 2 + 4);
    result.reserve(9000 * 2 + 4);
    for (int count = 0; count < 9000; ++count) {
        source += "a\n";
        result += "b\n";
    }
    source += "X\nY\n";
    result += "Y\nX\n";
    const auto passages = ExactLineCorrespondence{}.compare(source, result);
    CHECK(passages == std::vector<Passage>{{{0, source.size()}, {0, result.size()}, PassageKind::Ambiguous}});
}

// A lockfile upgrade that also moves one package's name line down past three
// lines that repeat in every package. The upgrade changes too many lines for
// the whole-pair Myers search under its scaled cap, so the pair splits at
// unique lines. The name line is unique and pins where it moved to, which
// leaves the three lines it passed changed. The split is refined around that
// package, so the passages are those of the whole-pair search with Myers'
// fixed cap: the name line moved, and the three lines Equal.
void aMovedUniqueLineAlignsAsTheWholePairDoes()
{
    constexpr std::size_t packages = 2000;
    std::mt19937 random(test_support::kLockfileSeed); // NOLINT(bugprone-random-generator-seed)
    std::vector<bool> bumped(packages);
    for (std::size_t index = 0; index < packages; ++index) bumped[index] = test_support::pick(random, 100) < 30;
    const auto source = test_support::lockfile("base", std::vector<bool>(packages));
    auto result = test_support::lockfile("theirs", bumped);
    const auto nameAt = result.find("\"vendor/package-1000\"");
    const auto lineBegin = result.rfind('\n', nameAt) + 1;
    const auto nameLine = result.substr(lineBegin, result.find('\n', nameAt) + 1 - lineBegin);
    result.erase(lineBegin, nameLine.size());
    result.insert(result.rfind('\n', result.find("\"reference\"", lineBegin)) + 1, nameLine);
    const auto whole = detail::myersPassages(source, result);
    if (!whole) throw test_support::Failure("the whole-pair Myers search with its fixed cap does not align the pair");
    CHECK(ExactLineCorrespondence{}.compare(source, result) == *whole);
    // The split alone pins the moved line, so the refinement made the difference.
    CHECK(detail::splitPassages(source, result, 2 * std::uint64_t{kMaxAlignmentCells}, kMaxAlignmentCells) != *whole);
}
}

int main()
{
    test_support::Suite suite("AlignmentLimitsTests");
    suite.run("only the part no path can align is ambiguous", onlyThePartNoPathCanAlignIsAmbiguous);
    suite.run("pairs whose line counts differ widely are admitted and aligned",
              pairsWhoseLineCountsDifferWidelyAreAdmittedAndAligned);
    suite.run("myers aligns up to its changed-line cap", myersAlignsUpToItsChangedLineCap);
    suite.run("the parts of a split share its work", thePartsOfASplitShareItsWork);
    suite.run("the parts of a split share their band budget", thePartsOfASplitShareTheirBandBudget);
    suite.run("swapped unique lines over exact limits stay ambiguous", swappedUniqueLinesOverExactLimitsStayAmbiguous);
    suite.run("a moved unique line aligns as the whole pair does", aMovedUniqueLineAlignsAsTheWholePairDoes);
    return suite.report();
}

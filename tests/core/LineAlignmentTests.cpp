// Line alignment: Myers and the banded fallback give the same passages, the fallback over the cap, and unique-line
// splits.
#include "TestHarness.h"
#include "core/Correspondence.h"
#include "core/ExactLineCorrespondence.h"
#include "core/PassageTestText.h"
#include "core/ResourceLimits.h"
#include "core/internal/LineAlignment.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace branch_truce;

namespace {
void pairsOverTheChangedLineCapFallBackToTheBandedAlignment()
{
    // 8000 fully different lines against 8000 are 16,000 changed lines, far
    // over Myers' cap of 8192, the square root of kMaxAlignmentCells. The
    // banded alignment's 8000 squared cells fit, so it aligns the pair as
    // before.
    const auto source = uniqueLines("source line ", 8000);
    const auto result = uniqueLines("result line ", 8000);
    CHECK(8192UL * 8192UL == kMaxAlignmentCells && 8000UL * 8000UL <= kMaxAlignmentCells);
    // No line is shared, so the banded alignment makes both whole texts one
    // Changed passage, as 1.5.2 did.
    CHECK(!detail::myersPassages(source, result));
    CHECK(ExactLineCorrespondence{}.compare(source, result)
          == std::vector<Passage>{{{0, source.size()}, {0, result.size()}, PassageKind::Changed}});
    CHECK_EQ(ExactLineCorrespondence{}.cost(source, result), 1UL);
}

void pairsOverBothLimitsSplitAtUniqueLines()
{
    // A shared first and last line around 8193 different lines against 8193
    // do not narrow the band. Its cells are still the 8195 squared line
    // pairs, over kMaxAlignmentCells, and the 16,386 changed lines are over
    // Myers' cap too. The first and last lines occur once in each text, so
    // the fallback keeps them Equal, and the lines between share nothing.
    const auto middle = uniqueLines("unique line ", 8193);
    const auto other = uniqueLines("other line ", 8193);
    const auto source = "first\n" + middle + "last\n";
    const auto result = "first\n" + other + "last\n";
    CHECK(8195UL * 8195UL > kMaxAlignmentCells);
    CHECK(!detail::myersPassages(source, result));
    CHECK(ExactLineCorrespondence{}.compare(source, result)
          == std::vector<Passage>{
              {{0, 6}, {0, 6}, PassageKind::Equal},
              {{6, 6 + middle.size()}, {6, 6 + other.size()}, PassageKind::Changed},
              {{6 + middle.size(), source.size()}, {6 + other.size(), result.size()}, PassageKind::Equal}});
    CHECK_EQ(ExactLineCorrespondence{}.cost(source, result), 1UL);
}

// The passages of Myers' path for a pair within its cap, after checking that
// the banded path gives the same kinds and byte ranges. A difference fails
// with both texts and both passage lists.
std::vector<Passage> passagesOfBothPaths(const std::string &source, const std::string &result)
{
    const auto banded = detail::hirschbergPassages(source, result);
    const auto myers = detail::myersPassages(source, result);
    if (myers && *myers == banded) return *myers;
    throw std::runtime_error("Myers and the banded alignment differ\nsource\n" + source + "result\n" + result
                             + "banded\n" + show(banded) + "myers\n" + (myers ? show(*myers) : "over its cap\n"));
}

void myersAndTheBandedAlignmentGiveTheSamePassages()
{
    // Every pair of the brute-force corpus that CorrespondenceTests.cpp checks
    // against the shared matches.
    const auto edges = allTexts(2);
    const auto middles = allTexts(4);
    for (const auto &prefix : edges)
        for (const auto &suffix : edges)
            for (const auto &sourceMiddle : middles)
                for (const auto &resultMiddle : middles) {
                    auto source = prefix;
                    auto result = prefix;
                    source.insert(source.end(), sourceMiddle.begin(), sourceMiddle.end());
                    result.insert(result.end(), resultMiddle.begin(), resultMiddle.end());
                    source.insert(source.end(), suffix.begin(), suffix.end());
                    result.insert(result.end(), suffix.begin(), suffix.end());
                    (void)passagesOfBothPaths(joined(source), joined(result));
                }
    // Long texts of two to four distinct lines, the result with edits spread
    // over the whole text, so ties and ambiguous gaps are everywhere and the
    // shared edges do not narrow the band. mt19937 gives the same numbers on
    // every platform, so the pairs are the same on every run.
    std::mt19937 random(20261119);
    const std::array<std::string, 4> alphabet{"a\n", "b\n", "c\n", "d\n"};
    for (int pair = 0; pair < 12; ++pair) {
        const auto letters = 2 + random() % 3;
        std::vector<std::string> source(400 + random() % 801);
        for (auto &line : source) line = alphabet[random() % letters];
        auto result = source;
        for (auto edits = 1 + random() % 80; edits > 0; --edits) {
            const auto at = random() % (result.size() + 1);
            const auto &line = alphabet[random() % letters];
            const auto position = result.begin() + static_cast<std::ptrdiff_t>(at);
            switch (random() % 3) {
            case 0: result.insert(position, line); break;
            case 1:
                if (at < result.size()) result.erase(position);
                break;
            default:
                if (at < result.size()) result[at] = line;
            }
        }
        // Within the banded alignment's limit whatever its band.
        CHECK(source.size() * result.size() <= kMaxAlignmentCells);
        const auto passages = passagesOfBothPaths(joined(source), joined(result));
        CHECK(std::any_of(passages.begin(), passages.end(),
                          [](const auto &passage) { return passage.kind == PassageKind::Ambiguous; }));
    }
}
}

int main()
{
    test_support::Suite suite("LineAlignmentTests");
    suite.run("pairs over the changed-line cap fall back to the banded alignment",
              pairsOverTheChangedLineCapFallBackToTheBandedAlignment);
    suite.run("pairs over both limits split at unique lines", pairsOverBothLimitsSplitAtUniqueLines);
    suite.run("myers and the banded alignment give the same passages", myersAndTheBandedAlignmentGiveTheSamePassages);
    return suite.report();
}

// Conflict marker recognition: marker lines, block assembly, known source text, marker length and
// where Git copied a launch block's side regions from.
#include "TestHarness.h"
#include "core/ConflictMarkers.h"
#include "core/Correspondence.h"
#include "core/ExactLineCorrespondence.h"
#include "core/MarkerResolution.h"
#include "core/ResourceLimits.h"
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace branch_truce;

namespace {
std::string block(std::size_t size)
{
    return std::string(size, '<') + " ours\nleft\n" + std::string(size, '=') + "\nright\n" + std::string(size, '>')
        + " theirs\n";
}

// A launch result and the sides Git merged into it, aligned by the exact-line algorithm.
CorrespondenceMap launchMap(const std::string &left, const std::string &right, const std::string &launch)
{
    FileSnapshots captured;
    captured.path = "regions.txt";
    captured.provenance.sessionId = "regions";
    captured.stage2 = SourceSnapshot{"left", "100644", left, {left, left, {}}, "commit", "Left"};
    captured.stage3 = SourceSnapshot{"right", "100644", right, {right, right, {}}, "commit", "Right"};
    captured.launchResult.text = {launch, launch, {}};
    return {1, std::make_shared<const FileSnapshots>(std::move(captured)), launch,
            std::make_shared<const ExactLineCorrespondence>()};
}

// The source range Git copied into the first launch block's region of `side`.
std::optional<ByteRange> firstRegionSource(const std::string &left, const std::string &right, const std::string &launch,
                                           SourceSide side)
{
    const auto mapping = launchMap(left, right, launch);
    const auto scan = resultMarkers(launch, kDefaultConflictMarkerSize, &mapping);
    CHECK(scan.blocks.size() == 1 && scan.orphans.empty());
    return launchRegionSources(mapping, scan, side).front();
}

void eachSideRegionIsFoundWhereGitCopiedItFrom()
{
    // Git merged the right side's second "title" line outside the block, so
    // only the view without the right region shows the left side's text.
    const std::string left = "title\n\nintro edited\n\nnext\n";
    const std::string right = "title\ntitle\n\nadded\nintro\nnext\n";
    for (const std::string base : {"", "||||||| base\nintro\n\n"}) {
        SCOPE(base.empty() ? "merge style" : "diff3 style");
        const auto launch =
            "title\ntitle\n\n<<<<<<< ours\nintro edited\n\n" + base + "=======\nadded\nintro\n>>>>>>> theirs\nnext\n";
        CHECK(firstRegionSource(left, right, launch, SourceSide::Stage2) == ByteRange{7, 21});
        CHECK(firstRegionSource(left, right, launch, SourceSide::Stage3) == ByteRange{13, 25});
        CHECK(!firstRegionSource(left, right, launch, SourceSide::Earlier));
    }
    // Several blocks: each region of one side is found in that side's source.
    const std::string many = "a\n<<<<<<< ours\nL1\n=======\nR1\n>>>>>>> theirs\nm\n"
                             "<<<<<<< ours\nL2\n=======\nR2\n>>>>>>> theirs\nz\n";
    const auto mapping = launchMap("a\nL1\nm\nL2\nz\n", "a\nR1\nm\nR2\nz\n", many);
    const auto scan = resultMarkers(many, kDefaultConflictMarkerSize, &mapping);
    CHECK(scan.blocks.size() == 2);
    CHECK(launchRegionSources(mapping, scan, SourceSide::Stage2)
          == std::vector<std::optional<ByteRange>>{ByteRange{2, 5}, ByteRange{7, 10}});
    CHECK(launchRegionSources(mapping, scan, SourceSide::Stage3)
          == std::vector<std::optional<ByteRange>>{ByteRange{2, 5}, ByteRange{7, 10}});
}

void aRegionAtTheEndOfTheTextLeavesOutTheLineEndingGitAdded()
{
    // Neither side ends with a newline. Git adds one to each region before
    // the next marker line.
    const std::string launch = "a\n<<<<<<< ours\nours\n=======\ntheirs\n>>>>>>> theirs\n";
    CHECK(firstRegionSource("a\nours", "a\ntheirs", launch, SourceSide::Stage2) == ByteRange{2, 6});
    CHECK(firstRegionSource("a\nours", "a\ntheirs", launch, SourceSide::Stage3) == ByteRange{2, 8});
    // A side that ends with a newline keeps its own.
    CHECK(firstRegionSource("a\nours\n", "a\ntheirs", launch, SourceSide::Stage2) == ByteRange{2, 7});
}

void anEmptyRegionIsFoundOnlyAtOnePosition()
{
    // The left side deleted "m": its empty region lies between "a" and "z".
    const std::string deleted = "a\n<<<<<<< ours\n=======\nm2\n>>>>>>> theirs\nz\n";
    CHECK(firstRegionSource("a\nz\n", "a\nm2\nz\n", deleted, SourceSide::Stage2) == ByteRange{2, 2});
    CHECK(firstRegionSource("a\nz\n", "a\nm2\nz\n", deleted, SourceSide::Stage3) == ByteRange{2, 5});
    // The left source holds "old" next to the empty region and the result
    // does not, so the region could lie before or after it.
    const std::string beside = "x\n<<<<<<< ours\n=======\nT\n>>>>>>> theirs\ny\n";
    CHECK(!firstRegionSource("x\nold\ny\n", "x\nT\ny\n", beside, SourceSide::Stage2));
    CHECK(firstRegionSource("x\nold\ny\n", "x\nT\ny\n", beside, SourceSide::Stage3) == ByteRange{2, 4});
}

void aRegionWhoseTextRepeatsInItsSourceHasNoRange()
{
    // The left source has "r" twice and its region once: either copy could be Git's.
    const std::string launch = "<<<<<<< ours\nr\n=======\nT\n>>>>>>> theirs\n";
    CHECK(!firstRegionSource("r\nr\n", "T\n", launch, SourceSide::Stage2));
    // Text the source does not hold unchanged is not located either.
    CHECK(
        !firstRegionSource("x\nr\nx\n", "T\n", "<<<<<<< ours\nr\nq\n=======\nT\n>>>>>>> theirs\n", SourceSide::Stage2));
    // A scan without blocks gives no ranges at all.
    const auto mapping = launchMap("r\n", "T\n", launch);
    CHECK(launchRegionSources(mapping, MarkerScan{}, SourceSide::Stage2).empty());
}

void anOrphanMarkerLineHidesOnlyTheBlockItIsIn()
{
    // An orphan line outside the block is not text of either side. Each side's
    // view drops it as it drops the block's marker lines.
    const std::string block = "<<<<<<< ours\nr\n=======\nT\n>>>>>>> theirs\n";
    for (const auto &orphaned : {"=======\n" + block, block + "=======\n", block + ">>>>>>> theirs\n"}) {
        SCOPE(test_support::quoted(orphaned));
        const auto mapping = launchMap("r\n", "T\n", orphaned);
        const auto scan = resultMarkers(orphaned, kDefaultConflictMarkerSize, &mapping);
        CHECK(scan.blocks.size() == 1 && scan.orphans.size() == 1);
        for (const auto side : {SourceSide::Stage2, SourceSide::Stage3})
            CHECK(launchRegionSources(mapping, scan, side) == std::vector<std::optional<ByteRange>>{ByteRange{0, 2}});
    }
    // A second separator line in the first block makes its regions uncertain:
    // either separator line could be Git's. That block gets no range on
    // either side, and the second block is still found.
    const std::string doubted = "a\n<<<<<<< ours\nL1\n=======\nR1\n=======\nR2\n>>>>>>> theirs\nm\n"
                                "<<<<<<< ours\nL2\n=======\nR3\n>>>>>>> theirs\nz\n";
    const auto mapping = launchMap("a\nL1\nm\nL2\nz\n", "a\nR1\nR2\nm\nR3\nz\n", doubted);
    const auto scan = resultMarkers(doubted, kDefaultConflictMarkerSize, &mapping);
    CHECK(scan.blocks.size() == 2 && scan.orphans.size() == 1);
    CHECK(launchRegionSources(mapping, scan, SourceSide::Stage2)
          == std::vector<std::optional<ByteRange>>{std::nullopt, ByteRange{7, 10}});
    CHECK(launchRegionSources(mapping, scan, SourceSide::Stage3)
          == std::vector<std::optional<ByteRange>>{std::nullopt, ByteRange{10, 13}});
}

// The result range of the anchor `id` when it is mapped, or nothing.
std::optional<ByteRange> mappedResult(const CorrespondenceMap &mapping, const std::string &id)
{
    const auto *anchor = mapping.anchor(id);
    if (!anchor || anchor->state != AnchorState::Mapped) return std::nullopt;
    return anchor->result;
}

void launchAnchorsSettleInTheRegionGitCopiedThemInto()
{
    // The block starts the text and both regions hold "x", so the whole
    // result leaves the left "x" ambiguous. The left side's view starts with
    // its region, after the dropped begin marker line.
    const std::string first = "<<<<<<< ours\nx\n=======\nx\nw\n>>>>>>> theirs\ny\n";
    auto settled = launchMap("x\ny\n", "x\nw\ny\n", first);
    CHECK(settled.bind({"x", SourceSide::Stage2, {0, 2}}) && settled.anchor("x")->state == AnchorState::Ambiguous);
    const auto scan = resultMarkers(first, kDefaultConflictMarkerSize, &settled);
    settleLaunchAnchors(settled, first, kDefaultConflictMarkerSize, &scan);
    CHECK(mappedResult(settled, "x") == ByteRange{13, 15});
    // The whole result maps the left "a" and "x" into the right region, where
    // the two lines follow each other, so settling leaves the left "x" there.
    // Placing moves only the anchors it names into the left region.
    const std::string apart = "<<<<<<< ours\nx\n=======\na\nx\n>>>>>>> theirs\n";
    auto placed = launchMap("a\nx\n", "a\nx\n", apart);
    CHECK(placed.bind({"named", SourceSide::Stage2, {2, 4}}) && placed.bind({"other", SourceSide::Stage2, {2, 4}}));
    CHECK(mappedResult(placed, "named") == ByteRange{25, 27} && mappedResult(placed, "other") == ByteRange{25, 27});
    const auto blocks = resultMarkers(apart, kDefaultConflictMarkerSize, &placed);
    settleLaunchAnchors(placed, apart, kDefaultConflictMarkerSize, &blocks);
    CHECK(mappedResult(placed, "named") == ByteRange{25, 27});
    placeLaunchAnchors(placed, blocks, {"named"});
    CHECK(mappedResult(placed, "named") == ByteRange{13, 15} && mappedResult(placed, "other") == ByteRange{25, 27});
}

void markerSizeFollowsGitsReadingOfTheAttribute()
{
    const std::pair<const char *, std::optional<std::size_t>> cases[] = {{"32", 32},
                                                                         {" 32", 32},
                                                                         {"+9", 9},
                                                                         {"32abc", 32},
                                                                         {"", 7},
                                                                         {"set", 7},
                                                                         {"unset", 7},
                                                                         {"0", 7},
                                                                         {"-5", 7},
                                                                         {"1024", 1024},
                                                                         {"1025", {}},
                                                                         {"99999999999999999999999", {}},
                                                                         {"-99999999999999999999", 7}};
    for (const auto &[attribute, size] : cases) CHECK(conflictMarkerSize(attribute) == size);
    CHECK(kMaxConflictMarkerSize == 1024 && kDefaultConflictMarkerSize == 7);
}

void longerMarkersAreRecognizedOnlyAtTheirLength()
{
    const auto scan = scanMarkers(block(32), {.markerSize = 32});
    CHECK(scan.orphans.empty() && scan.blocks.size() == 1);
    CHECK(scan.blocks.front().separator.line == 2 && scan.blocks.front().end.line == 4);
    CHECK(scanMarkers(block(32)) == MarkerScan{});
    CHECK(scanMarkers(block(7), {.markerSize = 32}) == MarkerScan{});
    CHECK(scanMarkers(block(7)).blocks.size() == 1);
}

void aCompleteBlockIsOneTypedRange()
{
    const std::string text = "a\n<<<<<<< ours\nleft\n=======\nright\n>>>>>>> theirs\nz\n";
    const auto scan = scanMarkers(text);
    CHECK(scan.orphans.empty() && scan.blocks.size() == 1 && scan.count() == 1);
    const auto &block = scan.blocks.front();
    CHECK(block.begin == (MarkerLine{MarkerKind::Begin, 1, {2, 15}}));
    CHECK(!block.base);
    CHECK(block.separator == (MarkerLine{MarkerKind::Separator, 3, {20, 28}}));
    CHECK(block.end == (MarkerLine{MarkerKind::End, 5, {34, 49}}));
    CHECK(text.substr(block.end.bytes.begin, block.end.bytes.end - block.end.bytes.begin) == ">>>>>>> theirs\n");
    CHECK(scan.first() == block.begin);
}

void aBlockWithABaseSectionKeepsTheBaseLine()
{
    const std::string text = "<<<<<<< ours\nleft\n||||||| base\nbase\n=======\nright\n>>>>>>> theirs";
    const auto scan = scanMarkers(text);
    CHECK(scan.orphans.empty() && scan.blocks.size() == 1);
    const auto &block = scan.blocks.front();
    CHECK(block.base == (MarkerLine{MarkerKind::Base, 2, {18, 31}}));
    CHECK(block.separator.line == 4 && block.end.line == 6);
    // The last line has no line ending.
    CHECK(block.end.bytes == (ByteRange{50, text.size()}));
}

void eachMarkerLineAloneIsAnOrphan()
{
    const std::array<std::pair<std::string, MarkerKind>, 4> lines{{{"<<<<<<< ours", MarkerKind::Begin},
                                                                   {"||||||| base", MarkerKind::Base},
                                                                   {"=======", MarkerKind::Separator},
                                                                   {">>>>>>> theirs", MarkerKind::End}}};
    for (const auto &[line, kind] : lines) {
        std::string text = "before\n";
        text += line;
        text += "\nafter\n";
        const auto scan = scanMarkers(text);
        CHECK(scan.blocks.empty() && scan.count() == 1);
        CHECK(scan.orphans == (std::vector<MarkerLine>{{kind, 1, {7, 8 + line.size()}}}));
    }
}

void markerLikeTextThatIsNotAWholeMarkerIsIgnored()
{
    const std::string text = "x <<<<<<< ours\n  =======\n<<<<<<<< eight\n======== heading\n"
                             ">>>>>>>theirs\n|||||| six\nend >>>>>>> theirs\n";
    CHECK(scanMarkers(text) == MarkerScan{});
}

void aSeparatorFollowedByACarriageReturnIsNotAMarkerLine()
{
    // Adapters convert line endings, so the engine never stores a carriage return.
    const std::string text = "<<<<<<< ours\r\nleft\r\n=======\r\nright\r\n>>>>>>> theirs\r\n";
    const auto scan = scanMarkers(text);
    CHECK(scan.blocks.empty() && scan.orphans.size() == 2);
    CHECK(scan.orphans.front().line == 0 && scan.orphans.back().line == 4);
}

void brokenAndNestedBlocksLeaveEveryMarkerLineCounted()
{
    const std::string text = "<<<<<<< a\n<<<<<<< b\nleft\n=======\nright\n>>>>>>> b\n"
                             "=======\n>>>>>>> a\n||||||| late\n";
    const auto scan = scanMarkers(text);
    CHECK(scan.blocks.size() == 1 && scan.blocks.front().begin.line == 1);
    std::vector<std::size_t> orphanLines;
    orphanLines.reserve(scan.orphans.size());
    for (const auto &line : scan.orphans) orphanLines.push_back(line.line);
    CHECK(orphanLines == (std::vector<std::size_t>{0, 6, 7, 8}));
    const auto first = scan.first();
    CHECK(scan.count() == 5 && first && first->line == 0);
}

void markerLikeLinesInsideKnownSourceTextAreSkipped()
{
    const std::string text = "Title\n=======\n<<<<<<< ours\nleft\n=======\nright\n>>>>>>> theirs\n";
    const auto plain = scanMarkers(text);
    CHECK(plain.blocks.size() == 1 && plain.orphans.size() == 1 && plain.orphans.front().line == 1);
    // Unordered, overlapping ranges merge, and the heading underline inside them is content.
    const auto filtered = scanMarkers(text, {.known = {{6, 14}, {0, 10}}});
    CHECK(filtered.orphans.empty() && filtered.blocks == plain.blocks);
    // Only a range covering the whole line makes it content.
    CHECK(scanMarkers(text, {.known = {{6, 13}}}) == plain);
    // Blocks are assembled from the lines left over.
    const std::string inside = "<<<<<<< ours\nTitle\n=======\n=======\nright\n>>>>>>> theirs\n";
    CHECK(scanMarkers(inside).orphans.size() == 1 && scanMarkers(inside).blocks.front().separator.line == 2);
    const auto assembled = scanMarkers(inside, {.known = {{13, 27}}});
    CHECK(assembled.orphans.empty() && assembled.blocks.size() == 1 && assembled.blocks.front().separator.line == 3);
}

void earlierTextIsContentOnlyInsideABaseRegion()
{
    const std::string text = "<<<<<<< ours\nleft\n||||||| base\nTitle\n=======\n=======\nright\n>>>>>>> theirs\n";
    const auto plain = scanMarkers(text);
    CHECK(plain.blocks.front().separator.line == 4 && plain.orphans.size() == 1 && plain.orphans.front().line == 5);
    // The underline lies in the earlier text, so the next separator closes the base.
    const auto assembled = scanMarkers(text, {.earlier = {{31, 45}}});
    CHECK(assembled.orphans.empty() && assembled.blocks.size() == 1);
    const auto &closing = assembled.blocks.front();
    CHECK(closing.base && closing.base->line == 2 && closing.separator.line == 5);
    // Earlier text before the base line or after the separator is not content.
    const std::string heading = "Title\n=======\n<<<<<<< ours\nleft\n=======\nright\n>>>>>>> theirs\n";
    CHECK(scanMarkers(heading, {.earlier = {{0, 14}}}) == scanMarkers(heading));
    CHECK(scanMarkers(heading, {.earlier = {{0, heading.size()}}}) == scanMarkers(heading));
    CHECK(scanMarkers(text, {.earlier = {{0, 31}, {31, 45}, {53, text.size()}}}) == assembled);
}

void aBaseEndingInASeparatorLineClosesWhereRightTextFollows()
{
    const std::string text = "<<<<<<< ours\nleft\n||||||| base\nTitle\n=======\n=======\nright\n>>>>>>> theirs\n";
    const ByteRange title{31, 37}, lines{37, 53}, right{53, 59};
    // Without right-side text after the second line, the first one closes the base.
    CHECK(scanMarkers(text, {.earlier = {title}, .uncertain = {lines}}) == scanMarkers(text));
    CHECK(scanMarkers(text, {.known = {right}, .earlier = {title}, .right = {right}})
          == scanMarkers(text, {.known = {right}}));
    const auto assembled =
        scanMarkers(text, {.known = {right}, .earlier = {title}, .uncertain = {lines}, .right = {right}});
    CHECK(assembled.orphans.empty() && assembled.blocks.size() == 1);
    const auto &closing = assembled.blocks.front();
    CHECK(closing.base && closing.base->line == 2 && closing.separator.line == 5);
    // The end marker shows an empty right region just as well.
    const std::string empty = "<<<<<<< ours\nleft\n||||||| base\nTitle\n=======\n=======\n>>>>>>> theirs\n";
    const auto closed = scanMarkers(empty, {.earlier = {title}, .uncertain = {lines}});
    CHECK(closed.orphans.empty() && closed.blocks.front().separator.line == 5);
    // A separator line the earlier text cannot hold still closes the base.
    CHECK(scanMarkers(text, {.known = {right}, .earlier = {title}, .uncertain = {{45, 53}}, .right = {right}})
          == scanMarkers(text, {.known = {right}}));
    // Outside a base region nothing changes.
    const std::string twoWay = "<<<<<<< ours\nleft\n=======\n=======\nright\n>>>>>>> theirs\n";
    CHECK(scanMarkers(twoWay, {.uncertain = {{18, 34}}, .right = {{34, 40}}}) == scanMarkers(twoWay));
}
}

int main()
{
    test_support::Suite suite("ConflictMarkersTests");
    suite.run("the marker length follows Git's reading of conflict-marker-size",
              markerSizeFollowsGitsReadingOfTheAttribute);
    suite.run("longer markers are recognized only at their length", longerMarkersAreRecognizedOnlyAtTheirLength);
    suite.run("a complete block is one typed range with line and byte bounds", aCompleteBlockIsOneTypedRange);
    suite.run("a block with a base section keeps the base line", aBlockWithABaseSectionKeepsTheBaseLine);
    suite.run("each marker line alone is an orphan", eachMarkerLineAloneIsAnOrphan);
    suite.run("marker-like text that is not a whole marker is ignored", markerLikeTextThatIsNotAWholeMarkerIsIgnored);
    suite.run("a separator followed by a carriage return is not a marker line",
              aSeparatorFollowedByACarriageReturnIsNotAMarkerLine);
    suite.run("broken and nested blocks leave every marker line counted",
              brokenAndNestedBlocksLeaveEveryMarkerLineCounted);
    suite.run("scanMarkers skips marker-like lines inside known source text",
              markerLikeLinesInsideKnownSourceTextAreSkipped);
    suite.run("scanMarkers counts earlier text as content only inside a base region",
              earlierTextIsContentOnlyInsideABaseRegion);
    suite.run("scanMarkers closes a base ending in a separator line where right text follows",
              aBaseEndingInASeparatorLineClosesWhereRightTextFollows);
    suite.run("ambiguous copied-region admission keeps unproved separators outstanding", [] {
        const std::string text = "<<<<<<< ours\nleft\n||||||| base\nbase\n=======\n=======\nright\n>>>>>>> theirs\n";
        const std::string earlier = "base\n=======\n";
        const std::string right = "right\n";
        const auto proven = scanMarkers(text, {.sources = RegionSources{earlier, right, {}}});
        CHECK(proven.blocks.size() == 1 && proven.orphans.empty());
        const auto refused = scanMarkers(text, {.sources = RegionSources{earlier, right, {}}, .analysisBudget = 0});
        CHECK(refused.blocks.size() == 1 && refused.orphans.size() == 1 && refused.count() > proven.count());
        std::string many = "<<<<<<< ours\nleft\n||||||| base\nbase\n";
        for (int i = 0; i < 1000; ++i) many += "=======\n";
        many += "right\n>>>>>>> theirs\n";
        const auto bounded = scanMarkers(many, {.sources = RegionSources{earlier, right, {}}, .analysisBudget = 64});
        CHECK(bounded.blocks.size() == 1 && bounded.orphans.size() == 999);
    });
    suite.run("each side region is found in its source where Git copied it from",
              eachSideRegionIsFoundWhereGitCopiedItFrom);
    suite.run("a region at the end of the text leaves out the line ending Git added",
              aRegionAtTheEndOfTheTextLeavesOutTheLineEndingGitAdded);
    suite.run("an empty region is found only at one position", anEmptyRegionIsFoundOnlyAtOnePosition);
    suite.run("a region whose text repeats or differs in its source has no range",
              aRegionWhoseTextRepeatsInItsSourceHasNoRange);
    suite.run("an orphan marker line hides only the block it is in", anOrphanMarkerLineHidesOnlyTheBlockItIsIn);
    suite.run("launch anchors settle in the region Git copied them into",
              launchAnchorsSettleInTheRegionGitCopiedThemInto);
    return suite.report();
}

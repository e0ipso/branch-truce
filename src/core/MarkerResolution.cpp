// Marker resolution ties conflict-marker blocks to choice sections and plans the edits that remove them.
#include "MarkerResolution.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <ranges>
#include <tuple>
#include <utility>

namespace branch_truce {
namespace {
// Index of a side region: 0 for the left side, 1 for the right side.
std::size_t sideIndex(SourceSide side) noexcept { return side == SourceSide::Stage3 ? 1 : 0; }

ByteRange sideRegion(const MarkerRange &block, SourceSide side)
{
    if (side == SourceSide::Stage3) return {block.separator.bytes.end, block.end.bytes.begin};
    return {block.begin.bytes.end, block.base ? block.base->bytes.begin : block.separator.bytes.begin};
}

// Git ends a side's last line before it writes the next marker line. In a
// block at the end of the text, a side whose captured text has no final
// newline ends its region with that added line ending, which is none of the
// side's text.
std::optional<ByteRange> addedEnding(const MarkerRange &block, SourceSide side, std::string_view text,
                                     const CorrespondenceMap &mapping)
{
    const auto region = sideRegion(block, side);
    const auto *source = mapping.source(side);
    if (!source || source->empty() || source->back() == '\n' || region.begin == region.end
        || block.end.bytes.end != text.size() || text[region.end - 1] != '\n')
        return std::nullopt;
    return ByteRange{region.end - 1, region.end};
}

// The side regions without the line endings Git added to them, and those endings.
struct BlockSides {
    std::array<ByteRange, 2> regions;
    std::array<std::optional<ByteRange>, 2> endings;
};

BlockSides blockSides(const MarkerRange &block, std::string_view text, const CorrespondenceMap &mapping)
{
    BlockSides result;
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3}) {
        const auto index = sideIndex(side);
        auto region = sideRegion(block, side);
        if (const auto ending = addedEnding(block, side, text, mapping)) {
            --region.end;
            result.endings[index] = ending;
        }
        result.regions[index] = region;
    }
    return result;
}

// The launch result as one side's text: each block keeps only that side's
// region, without a line ending Git added at the end of the text. An orphan
// marker line outside the blocks is no side's text, so it goes as a block's
// marker lines go. An orphan line inside a block makes Git's separator
// uncertain, so that block goes completely and keeps no region.
struct SideView {
    // Everything else: the marker lines, base text and other region of each
    // block, the orphan lines, and each block that holds an orphan line.
    std::vector<ByteRange> dropped;
    // The region each block keeps, in block order. Empty for a block that
    // holds an orphan line.
    std::vector<std::optional<ByteRange>> regions;
    // Whether a region left out a line ending Git added.
    bool ended = false;
};

SideView sideView(const MarkerScan &scan, SourceSide side, std::string_view text, const CorrespondenceMap &mapping)
{
    SideView view;
    view.dropped.reserve(scan.blocks.size() * 2 + scan.orphans.size());
    view.regions.reserve(scan.blocks.size());
    // Both lists are in text order, and no block holds another.
    auto orphan = scan.orphans.begin();
    for (const auto &block : scan.blocks) {
        const ByteRange extent{block.begin.bytes.begin, block.end.bytes.end};
        for (; orphan != scan.orphans.end() && orphan->bytes.end <= extent.begin; ++orphan)
            view.dropped.push_back(orphan->bytes);
        const auto inside = orphan;
        while (orphan != scan.orphans.end() && orphan->bytes.begin < extent.end) ++orphan;
        if (orphan != inside) {
            view.dropped.push_back(extent);
            view.regions.emplace_back();
            continue;
        }
        auto kept = sideRegion(block, side);
        if (addedEnding(block, side, text, mapping)) {
            --kept.end;
            view.ended = true;
        }
        view.dropped.push_back({extent.begin, kept.begin});
        view.dropped.push_back({kept.end, extent.end});
        view.regions.emplace_back(kept);
    }
    for (; orphan != scan.orphans.end(); ++orphan) view.dropped.push_back(orphan->bytes);
    return view;
}

// Whether `removed`, disjoint ranges, together cover all of `range`.
bool covered(ByteRange range, std::vector<ByteRange> removed)
{
    std::sort(removed.begin(), removed.end(), [](const auto &a, const auto &b) { return a.begin < b.begin; });
    auto at = range.begin;
    for (const auto &cut : removed)
        if (cut.begin <= at && at < cut.end) at = cut.end;
    return at >= range.end;
}

BlockFrame frame(const MarkerRange &block, std::string_view text)
{
    const auto base = block.base ? block.base->bytes.begin : block.separator.bytes.begin;
    return {std::string(slice(text, block.begin.bytes)), std::string(slice(text, {base, block.separator.bytes.begin})),
            std::string(slice(text, block.separator.bytes)), std::string(slice(text, block.end.bytes))};
}

void addPassages(MarkerContext &context, SourceSide side, const std::vector<Passage> &passages)
{
    for (const auto &passage : passages) {
        if (side == SourceSide::Earlier && passage.kind == PassageKind::Ambiguous)
            context.uncertain.push_back(passage.result);
        if (passage.kind != PassageKind::Equal) continue;
        (side == SourceSide::Earlier ? context.earlier : context.known).push_back(passage.result);
        if (side == SourceSide::Stage3) context.right.push_back(passage.result);
    }
}

// A deletion scope has no text to place, so it fills only an empty region.
bool fills(const CorrespondenceMap &mapping, const ChoiceTarget &target, ByteRange region)
{
    if (target.source.range.begin == target.source.range.end) return region.begin == region.end;
    const auto *anchor = mapping.anchor(target.source.contributionId);
    return anchor && anchor->state == AnchorState::Mapped && anchor->result == region;
}

// Ignored text is removed only where it is still exactly what the source
// put there: the range to remove, or nothing.
std::optional<ByteRange> removable(const ResultAnchor *anchor, ByteRange region)
{
    if (!anchor || anchor->state != AnchorState::Mapped || !anchor->result || anchor->handEdited
        || anchor->manualOverlap || !contains(region, *anchor->result))
        return std::nullopt;
    return anchor->result;
}

// The section whose two source scopes fill the block's side regions.
// The catalogue's section scopes that have a mapped result, per side and by
// where that result starts, built once per scan so each block finds its own
// scopes without walking every target.
class SectionScopes {
public:
    struct Entry {
        ByteRange result;
        std::size_t order = 0;
        const ChoiceTarget *target = nullptr;
    };

    SectionScopes(const ChoiceCatalogue &choices, const CorrespondenceMap &mapping)
    {
        const auto &targets = choices.targets();
        for (std::size_t order = 0; order < targets.size(); ++order) {
            const auto &target = targets[order];
            if (target.scope != ChoiceScope::Section || target.source.side == SourceSide::Earlier) continue;
            const auto side = sideIndex(target.source.side);
            if (side == 0 && target.source.range.begin == target.source.range.end)
                emptyLeft_.push_back({{}, order, &target});
            const auto *anchor = mapping.anchor(target.source.contributionId);
            if (!anchor || anchor->state != AnchorState::Mapped || !anchor->result) continue;
            mapped_[side].push_back({*anchor->result, order, &target});
        }
        for (auto &side : mapped_)
            std::sort(side.begin(), side.end(), [](const Entry &a, const Entry &b) {
                return std::tie(a.result.begin, a.order) < std::tie(b.result.begin, b.order);
            });
    }

    // The mapped scopes of `side` whose result starts in [from, to], in
    // catalogue order.
    [[nodiscard]] std::vector<Entry> startingIn(std::size_t side, std::size_t from, std::size_t to) const
    {
        const auto &list = mapped_[side];
        auto it = std::lower_bound(list.begin(), list.end(), from,
                                   [](const Entry &entry, std::size_t at) { return entry.result.begin < at; });
        std::vector<Entry> found;
        for (; it != list.end() && it->result.begin <= to; ++it) found.push_back(*it);
        std::sort(found.begin(), found.end(), [](const Entry &a, const Entry &b) { return a.order < b.order; });
        return found;
    }

    // The left section scopes of deletions, in catalogue order.
    [[nodiscard]] const std::vector<Entry> &emptyLeft() const noexcept { return emptyLeft_; }

private:
    std::array<std::vector<Entry>, 2> mapped_;
    std::vector<Entry> emptyLeft_;
};

// The first section, in catalogue order, whose two scopes fill the two
// regions exactly.
std::optional<std::string> filledSection(const ChoiceCatalogue &choices, const CorrespondenceMap &mapping,
                                         const SectionScopes &scopes, const std::array<ByteRange, 2> &regions)
{
    auto candidates = scopes.startingIn(0, regions[0].begin, regions[0].begin);
    if (regions[0].begin == regions[0].end) {
        candidates.insert(candidates.end(), scopes.emptyLeft().begin(), scopes.emptyLeft().end());
        std::sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) { return a.order < b.order; });
    }
    for (const auto &candidate : candidates) {
        const auto &left = *candidate.target;
        if (!fills(mapping, left, regions[0])) continue;
        const auto *right = choices.section(left.section, SourceSide::Stage3);
        if (right && fills(mapping, *right, regions[1])) return left.section;
    }
    return std::nullopt;
}

// The text before, between and after a side region's section scopes in text
// order: n + 1 ranges for n scopes. Git copies it into both side regions.
std::vector<ByteRange> sharedText(ByteRange region, const std::vector<ByteRange> &scopes)
{
    std::vector<ByteRange> result;
    result.reserve(scopes.size() + 1);
    auto begin = region.begin;
    for (const auto &scope : scopes) {
        result.push_back({begin, scope.begin});
        begin = scope.end;
    }
    result.push_back({begin, region.end});
    return result;
}

using PlacedScopes = std::array<std::vector<std::pair<ByteRange, std::string>>, 2>;

// Each side's mapped section scopes inside its region, in text order. A
// deletion's insertion point counts only strictly inside its region, where it
// lies between shared lines; at an edge it could belong outside the block.
PlacedScopes placedScopes(const SectionScopes &scopes, const std::array<ByteRange, 2> &regions)
{
    PlacedScopes placed;
    for (const auto index : {std::size_t{0}, std::size_t{1}}) {
        const auto region = regions[index];
        for (const auto &entry : scopes.startingIn(index, region.begin, region.end)) {
            const auto range = entry.result;
            if (range.begin == range.end ? region.begin < range.begin && range.end < region.end
                                         : contains(region, range))
                placed[index].emplace_back(range, entry.target->section);
        }
    }
    for (auto &side : placed)
        // A deletion goes before a scope that starts where it is.
        std::sort(side.begin(), side.end(), [](const auto &a, const auto &b) {
            return a.first.begin != b.first.begin ? a.first.begin < b.first.begin : a.first.end < b.first.end;
        });
    return placed;
}

// The sections of a block Git wrote around lines both sides share: each side
// region holds one mapped scope of every section, in the same order on both
// sides, and the same text around them. A section with a scope outside its
// region leaves the block untied.
std::vector<std::string> enclosedSections(const SectionScopes &catalogue, const std::array<ByteRange, 2> &regions,
                                          std::string_view text)
{
    const auto placed = placedScopes(catalogue, regions);
    const auto &[left, right] = placed;
    if (left.empty() || left.size() != right.size()) return {};
    std::vector<std::string> sections;
    std::array<std::vector<ByteRange>, 2> scopes;
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (left[i].second != right[i].second) return {};
        if (i && (left[i].first.begin < left[i - 1].first.end || right[i].first.begin < right[i - 1].first.end))
            return {};
        sections.push_back(left[i].second);
        scopes[0].push_back(left[i].first);
        scopes[1].push_back(right[i].first);
    }
    const auto leftShared = sharedText(regions[0], scopes[0]);
    const auto rightShared = sharedText(regions[1], scopes[1]);
    for (std::size_t i = 0; i < leftShared.size(); ++i)
        if (slice(text, leftShared[i]) != slice(text, rightShared[i])) return {};
    return sections;
}

// What the decisions of one marker section's block allow. Placed blocks with
// several sections (or many ignored line cuts) rebuild the block in one edit,
// keeping section order and bounding cleanup work independently of section
// count; single-section blocks with few cuts delete the markers and ignored
// text in place.
class BlockPlan {
public:
    BlockPlan(const ChoiceCatalogue &choices, const CorrespondenceMap &mapping, const Draft &draft,
              const std::map<std::string, Decision> &decided, const MarkerSection &found)
        : BlockPlan(choices, mapping, draft, decided, found, blockSides(found.block, draft.text, mapping))
    {}

    BlockPlan(const ChoiceCatalogue &choices, const CorrespondenceMap &mapping, const Draft &draft,
              const std::map<std::string, Decision> &decided, const MarkerSection &found, BlockSides sides)
        : choices_(choices),
          mapping_(mapping),
          draft_(draft),
          decided_(decided),
          found_(found),
          regions_(sides.regions),
          endings_(sides.endings)
    {
        const auto &block = found.block;
        const auto base = block.base ? block.base->bytes.begin : block.separator.bytes.begin;
        removals_ = {
            {block.begin.bytes, {}, {}}, {{base, block.separator.bytes.end}, {}, {}}, {block.end.bytes, {}, {}}};
        for (const auto &section : found.sections) addSection(section);
        if (!placed_ && found.sections.size() > 1) complete_ = false;
    }

    [[nodiscard]] std::vector<MarkerEdit> edits() const
    {
        if (!touched_ || !complete_) return {};
        if (!placed_) return withEndings(removals_);
        // MarkerPlanner::sections found the same shared text on both sides.
        const auto left = sharedText(regions_[0], scopes_[0]);
        if (found_.sections.size() > 1 || removals_.size() > 5) return rebuild(left);
        return withEndings(removeAround(left, sharedText(regions_[1], scopes_[1])));
    }

private:
    void addSection(const std::string &section)
    {
        bool accepted = false;
        cuts_.emplace_back();
        std::array<std::optional<std::uint64_t>, 2> order;
        for (const auto side : {SourceSide::Stage2, SourceSide::Stage3})
            if (const auto *target = choices_.section(section, side)) addSide(*target, order, accepted);
        complete_ = complete_ && accepted;
        const auto &leftOrder = order[0];
        const auto &rightOrder = order[1];
        rightFirst_.push_back(found_.sections.size() > 1 && leftOrder && rightOrder && *rightOrder < *leftOrder);
    }

    void addSide(const ChoiceTarget &target, std::array<std::optional<std::uint64_t>, 2> &order, bool &accepted)
    {
        const auto index = sideIndex(target.source.side);
        const auto region = regions_[index];
        const auto *anchor = mapping_.anchor(target.source.contributionId);
        // A deletion's insertion point lies outside the block.
        if (anchor && anchor->result && contains(region, *anchor->result))
            scopes_[index].push_back(*anchor->result);
        else
            placed_ = false;
        auto ignored = tally(target, order[index], accepted);
        const bool all = ignored.size() == target.decisions.size();
        if (all) ignored = {target.source.contributionId};
        for (const auto &id : ignored) {
            if (all && region.begin == region.end) continue;
            const auto removed = removable(mapping_.anchor(id), region);
            if (!removed) {
                complete_ = false;
                continue;
            }
            removals_.push_back({*removed, id, {}});
            cuts_.back()[index].push_back(*removed);
        }
    }

    // The ignored decisions of a scope, noting undecided and accepted ones.
    std::vector<std::string> tally(const ChoiceTarget &target, std::optional<std::uint64_t> &order, bool &accepted)
    {
        std::vector<std::string> ignored;
        for (const auto &id : target.decisions) {
            touched_ = touched_ || decided_.contains(id);
            const auto value = draft_.decisions.find(id);
            if (value == draft_.decisions.end() || value->second.value == DecisionValue::Undecided) {
                complete_ = false;
            } else if (value->second.value == DecisionValue::Accepted) {
                accepted = true;
                if (value->second.order && (!order || *value->second.order < *order)) order = value->second.order;
            } else {
                ignored.push_back(id);
            }
        }
        return ignored;
    }

    // Each section's kept text, left before right unless a combination put
    // right first, between the left copies of the shared lines.
    [[nodiscard]] std::vector<MarkerEdit> rebuild(const std::vector<ByteRange> &left) const
    {
        std::vector<KeptSpan> spans;
        for (std::size_t i = 0; i < found_.sections.size(); ++i) {
            spans.push_back({left[i], {}});
            for (const auto index :
                 rightFirst_[i] ? std::array<std::size_t, 2>{1, 0} : std::array<std::size_t, 2>{0, 1}) {
                auto kept = cuts_[i][index];
                std::sort(kept.begin(), kept.end(), [](const auto &a, const auto &b) { return a.begin < b.begin; });
                for (std::size_t at = 0; at < kept.size(); ++at)
                    if (!contains(scopes_[index][i], kept[at]) || (at && kept[at].begin < kept[at - 1].end)) return {};
                spans.push_back({scopes_[index][i], std::move(kept)});
            }
        }
        spans.push_back({left.back(), {}});
        const auto &block = found_.block;
        return {{{block.begin.bytes.begin, block.end.bytes.end}, {}, separated(spans)}};
    }

    // A line ending Git added after a side's text stays only between that
    // text and kept text after it in the block. Otherwise the chosen text
    // keeps its side's missing final newline.
    [[nodiscard]] std::vector<MarkerEdit> withEndings(std::vector<MarkerEdit> edits) const
    {
        std::vector<ByteRange> removed;
        removed.reserve(edits.size());
        for (const auto &edit : edits) removed.push_back(edit.range);
        for (const auto index : {std::size_t{0}, std::size_t{1}}) {
            const auto &ending = endings_[index];
            if (!ending) continue;
            const bool unended = !covered({ending->begin - 1, ending->begin}, removed);
            // Only the right region's text follows the left region's ending.
            const bool followed = index == 0 && !covered(regions_[1], removed);
            if (!unended || !followed) edits.push_back({*ending, {}, {}});
        }
        return edits;
    }

    // The last byte a span keeps, if any.
    [[nodiscard]] static std::optional<std::size_t> lastKept(const KeptSpan &kept)
    {
        auto end = kept.span.end;
        for (const auto &cut : std::views::reverse(kept.dropped))
            if (cut.end == end) end = cut.begin;
        if (end == kept.span.begin) return std::nullopt;
        return end - 1;
    }

    // The line ending Git added after the side text whose last byte is `last`.
    [[nodiscard]] std::optional<ByteRange> endingAfter(std::size_t last) const
    {
        for (std::size_t index = 0; index < endings_.size(); ++index)
            if (endings_[index] && regions_[index].end == last + 1) return endings_[index];
        return std::nullopt;
    }

    // The rebuilt spans, with the line ending Git added after a side's text
    // wherever that text ends without one and more kept text follows.
    [[nodiscard]] std::vector<KeptSpan> separated(const std::vector<KeptSpan> &spans) const
    {
        std::vector<KeptSpan> result;
        result.reserve(spans.size() * 2);
        std::optional<ByteRange> pending;
        for (const auto &kept : spans) {
            const auto last = lastKept(kept);
            if (last) {
                if (pending) result.push_back({*pending, {}});
                pending = draft_.text[*last] == '\n' ? std::nullopt : endingAfter(*last);
            }
            result.push_back(kept);
        }
        return result;
    }

    // For a single-section placed block, keep the left copy of shared text
    // before the section and the right copy after it.
    [[nodiscard]] std::vector<MarkerEdit> removeAround(const std::vector<ByteRange> &left,
                                                       const std::vector<ByteRange> &right) const
    {
        auto result = removals_;
        for (std::size_t i = 0; i < left.size() && i < right.size(); ++i) {
            const auto removed = i == 0 ? right[i] : left[i];
            if (removed.begin != removed.end) result.push_back({removed, {}, {}});
        }
        return result;
    }

    const ChoiceCatalogue &choices_;
    const CorrespondenceMap &mapping_;
    const Draft &draft_;
    const std::map<std::string, Decision> &decided_;
    const MarkerSection &found_;
    std::array<ByteRange, 2> regions_;
    // The line ending Git added after each side's text, if any.
    std::array<std::optional<ByteRange>, 2> endings_;
    std::vector<MarkerEdit> removals_;
    bool touched_ = false;
    bool complete_ = true;
    bool placed_ = true;
    // Per section, the ignored text of each side.
    std::vector<std::array<std::vector<ByteRange>, 2>> cuts_;
    std::array<std::vector<ByteRange>, 2> scopes_;
    // Per section of a split block, whether a combination ordered its right
    // text before its left text. Each scope still holds its own side.
    std::vector<bool> rightFirst_;
};
}

MarkerScan resultMarkers(std::string_view text, std::size_t markerSize, const CorrespondenceMap *mapping,
                         const LaunchFrames *launch)
{
    MarkerContext context;
    context.markerSize = markerSize;
    if (!mapping) return scanMarkers(text, std::move(context));
    const auto *earlier = mapping->source(SourceSide::Earlier);
    const auto *right = mapping->source(SourceSide::Stage3);
    if (earlier && right) context.sources = RegionSources{*earlier, *right, {}};
    if (context.sources && launch)
        for (const auto &frame : *launch)
            if (!frame.base.empty()) context.sources->bases.emplace_back(frame.base);
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3, SourceSide::Earlier})
        if (const auto *passages = mapping->passages(side)) addPassages(context, side, *passages);
    return scanMarkers(text, std::move(context));
}

LaunchFrames launchFrames(std::string_view text, const MarkerScan &scan)
{
    LaunchFrames frames;
    for (const auto &block : scan.blocks) frames.insert(frame(block, text));
    return frames;
}

SectionPlacement placeSections(const std::vector<ChoiceTarget> &targets, const CorrespondenceMap &mapping,
                               const MarkerScan &scan)
{
    SectionPlacement result;
    if (scan.blocks.empty()) return result;
    const auto inBlock = [&](ByteRange range) {
        return std::any_of(scan.blocks.begin(), scan.blocks.end(), [&](const auto &block) {
            if (range.begin != range.end) return overlaps(range, {block.begin.bytes.begin, block.end.bytes.end});
            return block.begin.bytes.end <= range.begin && range.end <= block.end.bytes.begin;
        });
    };
    std::set<std::string> mapped;
    for (const auto &target : targets) {
        if (target.scope != ChoiceScope::Section) continue;
        const auto *anchor = mapping.anchor(target.source.contributionId);
        if (!anchor || anchor->state != AnchorState::Mapped || !anchor->result) continue;
        if (inBlock(*anchor->result))
            result.inside.insert(target.section);
        else if (anchor->result->begin != anchor->result->end)
            mapped.insert(target.section);
    }
    for (const auto &section : mapped)
        if (!result.inside.contains(section)) result.outside.insert(section);
    return result;
}

void settleLaunchAnchors(CorrespondenceMap &mapping, std::string_view text, std::size_t markerSize,
                         const MarkerScan *scan)
{
    const auto scanned = scan ? MarkerScan{} : resultMarkers(text, markerSize, &mapping);
    const auto &markers = scan ? *scan : scanned;
    if (markers.blocks.empty()) return;
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3}) {
        const auto view = sideView(markers, side, text, mapping);
        // Without Git's added line ending, the side's last line can equal its
        // source where the whole result showed it changed.
        mapping.settle(side, view.dropped, view.ended);
    }
}

void placeLaunchAnchors(CorrespondenceMap &mapping, const MarkerScan &scan, const std::set<std::string> &ids)
{
    if (scan.blocks.empty()) return;
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3})
        mapping.place(side, sideView(scan, side, mapping.text(), mapping).dropped, ids);
}

namespace {
// The one range of `source` between `from` and `to` that holds `text` and
// starts and ends on line boundaries. nullopt for empty text, or when there is
// no such range or more than one.
std::optional<ByteRange> uniqueOccurrence(std::string_view source, std::string_view text, std::size_t from,
                                          std::size_t to)
{
    if (text.empty() || from > to || to > source.size()) return std::nullopt;
    std::optional<ByteRange> found;
    for (auto at = source.find(text, from); at != std::string_view::npos && at + text.size() <= to;
         at = source.find(text, at + 1)) {
        const auto end = at + text.size();
        if ((at != 0 && source[at - 1] != '\n') || (end != source.size() && text.back() != '\n')) continue;
        if (found) return std::nullopt;
        found = ByteRange{at, end};
    }
    return found;
}
}

std::vector<std::optional<ByteRange>> launchRegionSources(const CorrespondenceMap &mapping, const MarkerScan &scan,
                                                          SourceSide side)
{
    std::vector<std::optional<ByteRange>> result;
    result.reserve(scan.blocks.size());
    for (const auto &found : launchRegions(mapping, scan, side))
        result.push_back(found ? std::optional{found->source} : std::nullopt);
    return result;
}

std::vector<std::optional<RegionSource>> launchRegions(const CorrespondenceMap &mapping, const MarkerScan &scan,
                                                       SourceSide side)
{
    std::vector<std::optional<RegionSource>> result(scan.blocks.size());
    if (side == SourceSide::Earlier) return result;
    const auto view = sideView(scan, side, mapping.text(), mapping);
    std::vector<ByteRange> regions;
    std::vector<std::size_t> blocks;
    for (std::size_t block = 0; block < view.regions.size(); ++block) {
        const auto &region = view.regions[block];
        if (!region) continue;
        regions.push_back(*region);
        blocks.push_back(block);
    }
    const auto located = mapping.located(side, view.dropped, regions);
    for (std::size_t i = 0; i < blocks.size(); ++i)
        if (located[i]) result[blocks[i]] = RegionSource{regions[i], *located[i]};
    // Git copies a region from its side verbatim, so text that occurs once in
    // that side between the ranges of the blocks around it came from there.
    const auto *source = mapping.source(side);
    if (!source) return result;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (located[i]) continue;
        std::size_t from = 0;
        for (auto before = i; before-- > 0;)
            if (const auto &found = result[blocks[before]]) {
                from = found->source.end;
                break;
            }
        std::size_t to = source->size();
        for (auto after = i + 1; after < blocks.size(); ++after)
            if (located[after]) {
                to = located[after]->begin;
                break;
            }
        if (const auto occurrence = uniqueOccurrence(*source, slice(mapping.text(), regions[i]), from, to))
            result[blocks[i]] = RegionSource{regions[i], *occurrence};
    }
    return result;
}

std::vector<MarkerSection> MarkerPlanner::sections(std::string_view text, const CorrespondenceMap &mapping,
                                                   const MarkerScan *scan) const
{
    std::vector<MarkerSection> result;
    const auto scanned = scan ? MarkerScan{} : resultMarkers(text, markerSize_, &mapping, &launch_);
    const SectionScopes scopes(choices_, mapping);
    for (const auto &block : (scan ? *scan : scanned).blocks) {
        if (!launch_.contains(frame(block, text))) continue;
        const auto regions = blockSides(block, text, mapping).regions;
        if (auto section = filledSection(choices_, mapping, scopes, regions))
            result.push_back({block, {std::move(*section)}});
        else if (auto sections = enclosedSections(scopes, regions, text); !sections.empty())
            result.push_back({block, std::move(sections)});
    }
    return result;
}

std::vector<MarkerEdit> MarkerPlanner::edits(const Draft &draft, const CorrespondenceMap &mapping,
                                             const std::map<std::string, Decision> &decided,
                                             const std::vector<MarkerSection> &sections) const
{
    std::vector<MarkerEdit> result;
    for (const auto &found : sections) {
        const auto edits = BlockPlan(choices_, mapping, draft, decided, found).edits();
        result.insert(result.end(), edits.begin(), edits.end());
    }
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) { return a.range.begin > b.range.begin; });
    return result;
}

}

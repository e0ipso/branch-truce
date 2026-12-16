// The choice catalogue lists the source scopes a user can accept or ignore.
#include "ChoiceCatalogue.h"
#include "ResourceLimits.h"
#include <stdexcept>

#include <algorithm>
#include <map>
#include <optional>
#include <set>

namespace branch_truce {
namespace {
// Decision and contribution IDs are recorded in recovery journals, so each
// side has a fixed token that does not follow the enumeration's order.
const char *sideToken(SourceSide side) noexcept
{
    switch (side) {
    case SourceSide::Earlier: return "0";
    case SourceSide::Stage2: return "1";
    case SourceSide::Stage3: return "2";
    }
    return "?";
}

std::string rangeId(SourceSide side, ByteRange range)
{
    return std::string(sideToken(side)) + "/" + std::to_string(range.begin) + "/" + std::to_string(range.end);
}

// Conservative retained bytes for one choice anchor across ChoiceCatalogue,
// CorrespondenceMap (with one side's capture identity) and Draft decisions.
std::size_t entryBytes(const FileSnapshots &snapshots) noexcept
{
    const auto objectId = std::max(snapshots.stage2 ? snapshots.stage2->objectId.size() : std::size_t{0},
                                   snapshots.stage3 ? snapshots.stage3->objectId.size() : std::size_t{0});
    return 512 + snapshots.path.size() + snapshots.provenance.sessionId.size() + objectId;
}

void reserveMetadata(MetadataBudget &budget, std::size_t anchors, const FileSnapshots &snapshots)
{
    if (!budget.take(anchors, entryBytes(snapshots))) throw std::length_error("Comparison metadata limit");
}

// One line pick per line of `range`, or one empty pick for an empty range.
std::vector<SourceAnchor> lines(SourceSide side, std::string_view text, ByteRange range)
{
    std::vector<SourceAnchor> result;
    auto begin = range.begin;
    do {
        const ByteRange line{begin, std::min(range.end, lineAt(text, begin).end)};
        result.push_back({"pick/" + rangeId(side, line), side, line});
        begin = line.end;
    } while (begin < range.end);
    return result;
}

void addSection(std::vector<ChoiceTarget> &result, const std::string &section, SourceSide side, ByteRange range,
                const std::vector<SourceAnchor> &picks)
{
    std::vector<std::string> ids;
    ids.reserve(picks.size());
    for (const auto &pick : picks) ids.push_back(pick.contributionId);
    result.push_back({{"section/" + rangeId(side, range), side, range}, ChoiceScope::Section, section, ids});
    for (const auto &pick : picks)
        if (pick.range.begin != pick.range.end)
            result.push_back({pick, ChoiceScope::Line, section, {pick.contributionId}});
}

// The one decision of a section side that has no line picks: taking or
// leaving the whole scope.
std::string wholeId(SourceSide side, ByteRange range) { return "side/" + rangeId(side, range); }

// The scope of one side of a section. A whole scope has one decision for all
// its lines and no line picks; an empty scope is the same either way.
void addScope(std::vector<ChoiceTarget> &result, const std::string &section, SourceSide side, std::string_view text,
              ByteRange range, bool whole)
{
    if (whole && range.begin != range.end)
        result.push_back(
            {{"section/" + rangeId(side, range), side, range}, ChoiceScope::Section, section, {wholeId(side, range)}});
    else
        addSection(result, section, side, range, lines(side, text, range));
}

std::string sectionId(ByteRange left, ByteRange right)
{
    return "region/" + rangeId(SourceSide::Stage2, left) + "/" + rangeId(SourceSide::Stage3, right);
}

// The section scope of one side without its line picks. An empty scope keeps
// its one decision, because that decision needs an anchor of its own.
void addCandidate(std::vector<ChoiceTarget> &result, const std::string &section, SourceSide side, ByteRange range)
{
    std::vector<std::string> ids;
    if (range.begin == range.end) ids.push_back("pick/" + rangeId(side, range));
    result.push_back({{"section/" + rangeId(side, range), side, range}, ChoiceScope::Section, section, ids});
}

// The scopes of the section between `left` of the left text and `right` of
// the right text, left side first.
void addSections(std::vector<ChoiceTarget> &result, std::string_view leftText, std::string_view rightText,
                 ByteRange left, ByteRange right, bool whole = false)
{
    const auto section = sectionId(left, right);
    addScope(result, section, SourceSide::Stage2, leftText, left, whole);
    addScope(result, section, SourceSide::Stage3, rightText, right, whole);
}

// One section of sectionChoices(): its two scopes, the entries reserveMetadata()
// charges for its line picks, and whether it has whole scopes instead.
struct SectionPlan {
    ByteRange left;
    ByteRange right;
    std::size_t picks = 0;
    bool whole = false;
};

// The entries of a section with whole scopes: one decision a side and the
// two section scopes.
constexpr std::size_t kWholePicks = 4;

SectionPlan sectionPlan(std::string_view leftText, std::string_view rightText, ByteRange left, ByteRange right)
{
    const auto picks = std::max(std::size_t{1}, lineCount(slice(leftText, left)))
        + std::max(std::size_t{1}, lineCount(slice(rightText, right))) + 2;
    return {left, right, picks};
}

// The plans of the sections of `sections`, in the order they come: each
// section's two scopes, of the `left` and `right` texts, and the picks of
// their lines. Throws std::invalid_argument when a section lacks the scope of
// a side.
std::vector<SectionPlan> sectionPlans(std::string_view left, std::string_view right,
                                      const std::vector<ChoiceTarget> &sections)
{
    std::vector<std::pair<std::optional<ByteRange>, std::optional<ByteRange>>> scopes;
    std::map<std::string, std::size_t, std::less<>> index;
    for (const auto &target : sections) {
        if (target.scope != ChoiceScope::Section || target.source.side == SourceSide::Earlier) continue;
        const auto [found, added] = index.try_emplace(target.section, scopes.size());
        if (added) scopes.emplace_back();
        auto &pair = scopes[found->second];
        (target.source.side == SourceSide::Stage2 ? pair.first : pair.second) = target.source.range;
    }
    std::vector<SectionPlan> plans;
    plans.reserve(scopes.size());
    for (const auto &[leftScope, rightScope] : scopes) {
        if (!leftScope || !rightScope) throw std::invalid_argument("A section needs a scope of each side");
        plans.push_back(sectionPlan(left, right, *leftScope, *rightScope));
    }
    return plans;
}

std::size_t totalPicks(const std::vector<SectionPlan> &plans) noexcept
{
    std::size_t picks = 0;
    for (const auto &plan : plans) picks += plan.picks;
    return picks;
}

void addPlans(std::vector<ChoiceTarget> &result, std::string_view left, std::string_view right,
              const std::vector<SectionPlan> &plans)
{
    for (const auto &plan : plans) addSections(result, left, right, plan.left, plan.right, plan.whole);
}

// How many anchors `budget` admits at the cost reserveMetadata() charges.
std::size_t admissiblePicks(const MetadataBudget &budget, const FileSnapshots &snapshots) noexcept
{
    return std::min(budget.entries, budget.bytes / entryBytes(snapshots));
}

// Gives whole scopes to the sections with the most picks, largest first and
// then in order, until the picks of all sections fit `admitted`. Returns the
// picks that remain.
std::size_t wholeLargest(std::vector<SectionPlan *> largest, std::size_t picks, std::size_t admitted)
{
    std::stable_sort(largest.begin(), largest.end(), [](const auto *a, const auto *b) { return a->picks > b->picks; });
    for (auto *plan : largest) {
        if (picks <= admitted || plan->picks <= kWholePicks) break;
        picks -= plan->picks - kWholePicks;
        plan->picks = kWholePicks;
        plan->whole = true;
    }
    return picks;
}

std::size_t wholeLargest(std::vector<SectionPlan> &plans, std::size_t picks, std::size_t admitted)
{
    std::vector<SectionPlan *> largest;
    largest.reserve(plans.size());
    for (auto &plan : plans) largest.push_back(&plan);
    return wholeLargest(std::move(largest), picks, admitted);
}

// Makes the blocks with the most sections, most first and then in order, one
// section of their whole regions with whole scopes, until the picks of all
// sections fit `admitted`. Returns the picks that remain.
std::size_t wholeBlocks(std::vector<std::vector<SectionPlan>> &plans, const std::vector<BlockRegions> &blocks,
                        std::size_t picks, std::size_t admitted)
{
    std::vector<std::size_t> most(plans.size());
    for (std::size_t block = 0; block < most.size(); ++block) most[block] = block;
    std::stable_sort(most.begin(), most.end(),
                     [&](std::size_t a, std::size_t b) { return plans[a].size() > plans[b].size(); });
    for (const auto block : most) {
        if (picks <= admitted || plans[block].size() <= 1) break;
        picks -= totalPicks(plans[block]) - kWholePicks;
        plans[block] = {{blocks[block].left, blocks[block].right, kWholePicks, true}};
    }
    return picks;
}

// The left and right scopes of one section.
using ScopePair = std::pair<ByteRange, ByteRange>;

// Whether a scope of `pair` is empty at the front or back edge of its
// nonempty region in `regions`.
bool emptyAtEdge(const ScopePair &pair, const ScopePair &regions, bool front) noexcept
{
    const auto atEdge = [front](ByteRange scope, ByteRange region) {
        return scope.begin == scope.end && region.begin != region.end
            && scope.begin == (front ? region.begin : region.end);
    };
    return atEdge(pair.first, regions.first) || atEdge(pair.second, regions.second);
}

// A marker block places an empty scope only strictly inside its region,
// because at an edge it could belong outside the block. A section with a
// scope empty at an edge of a block's regions joins the next section inward,
// with the lines both share between them, or, without one, becomes the whole
// regions.
void joinEdge(std::vector<ScopePair> &scopes, const ScopePair &regions, bool front)
{
    if (scopes.empty() || !emptyAtEdge(front ? scopes.front() : scopes.back(), regions, front)) return;
    if (scopes.size() == 1) {
        scopes.front() = regions;
        return;
    }
    const auto &first = front ? scopes[0] : scopes[scopes.size() - 2];
    const auto &second = front ? scopes[1] : scopes.back();
    const ScopePair joined{{first.first.begin, second.first.end}, {first.second.begin, second.second.end}};
    scopes.erase(front ? scopes.begin() : scopes.end() - 1);
    (front ? scopes.front() : scopes.back()) = joined;
}

// Insertions at a changed range's boundary can depend on its ordering, so
// they compete with that range too.
bool competes(ByteRange first, ByteRange second)
{
    if (first.begin == first.end) return second.begin <= first.begin && first.begin <= second.end;
    if (second.begin == second.end) return first.begin <= second.begin && second.begin <= first.end;
    return first == second || overlaps(first, second);
}

// Whether any change in `passages`, one side against the earlier version,
// competes with `range` of that side.
bool changed(const std::vector<Passage> &passages, ByteRange range)
{
    return std::any_of(passages.begin(), passages.end(), [&](const auto &passage) {
        return passage.kind != PassageKind::Equal && competes(passage.result, range);
    });
}
std::vector<ScopePair> blockScopes(std::string_view leftText, std::string_view rightText,
                                   const CorrespondenceAlgorithm &compare, ByteRange left, ByteRange right)
{
    std::vector<ScopePair> scopes;
    for (const auto &passage : compare.compare(slice(leftText, left), slice(rightText, right)))
        if (passage.kind != PassageKind::Equal)
            scopes.push_back({{left.begin + passage.source.begin, left.begin + passage.source.end},
                              {right.begin + passage.result.begin, right.begin + passage.result.end}});
    const ScopePair regions{left, right};
    joinEdge(scopes, regions, true);
    joinEdge(scopes, regions, false);
    if (scopes.empty()) scopes.push_back(regions);
    return scopes;
}
}

std::vector<ChoiceTarget> filteredCandidateSections(const FileSnapshots &snapshots,
                                                    const CorrespondenceAlgorithm &compare,
                                                    const std::function<bool(ByteRange, ByteRange)> &keep,
                                                    MetadataBudget budget)
{
    if (!snapshots.stage2 || !snapshots.stage3) return {};
    const auto passages = compare.compare(snapshots.stage2->worktree.utf8, snapshots.stage3->worktree.utf8);
    std::vector<ScopePair> kept;
    for (const auto &passage : passages) {
        if (passage.kind == PassageKind::Equal) continue;
        if (keep && !keep(passage.source, passage.result)) continue;
        // Reserve both section scopes before constructing them. Their anchors
        // are admitted when they are bound.
        if (!budget.take(2, entryBytes(snapshots))) throw std::length_error("Comparison metadata limit");
        kept.emplace_back(passage.source, passage.result);
    }
    std::vector<ChoiceTarget> result;
    result.reserve(kept.size() * 2);
    for (const auto &[left, right] : kept) {
        const auto section = sectionId(left, right);
        addCandidate(result, section, SourceSide::Stage2, left);
        addCandidate(result, section, SourceSide::Stage3, right);
    }
    return result;
}

std::vector<ChoiceTarget> candidateSections(const FileSnapshots &snapshots, const CorrespondenceAlgorithm &compare,
                                            MetadataBudget budget)
{
    return filteredCandidateSections(snapshots, compare, {}, budget);
}

std::vector<ChoiceTarget> blockCandidates(const FileSnapshots &snapshots, const CorrespondenceAlgorithm &compare,
                                          ByteRange left, ByteRange right)
{
    if (!snapshots.stage2 || !snapshots.stage3) return {};
    const auto scopes =
        blockScopes(snapshots.stage2->worktree.utf8, snapshots.stage3->worktree.utf8, compare, left, right);
    std::vector<ChoiceTarget> result;
    result.reserve(scopes.size() * 2);
    for (const auto &[leftScope, rightScope] : scopes) {
        const auto section = sectionId(leftScope, rightScope);
        addCandidate(result, section, SourceSide::Stage2, leftScope);
        addCandidate(result, section, SourceSide::Stage3, rightScope);
    }
    return result;
}

std::vector<ChoiceTarget> sectionChoices(const FileSnapshots &snapshots, const std::vector<ChoiceTarget> &sections,
                                         MetadataBudget budget)
{
    if (!snapshots.stage2 || !snapshots.stage3) return {};
    const auto &left = snapshots.stage2->worktree.utf8;
    const auto &right = snapshots.stage3->worktree.utf8;
    auto plans = sectionPlans(left, right, sections);
    auto picks = totalPicks(plans);
    if (const auto admitted = admissiblePicks(budget, snapshots); picks > admitted)
        picks = wholeLargest(plans, picks, admitted);
    reserveMetadata(budget, picks, snapshots);
    std::vector<ChoiceTarget> result;
    addPlans(result, left, right, plans);
    return result;
}

BlockChoices blockSectionChoices(const FileSnapshots &snapshots, const CorrespondenceAlgorithm &compare,
                                 const std::vector<BlockRegions> &blocks, const std::vector<ChoiceTarget> &extra,
                                 MetadataBudget budget)
{
    BlockChoices result;
    result.blocks.resize(blocks.size());
    if (!snapshots.stage2 || !snapshots.stage3) return result;
    const auto &left = snapshots.stage2->worktree.utf8;
    const auto &right = snapshots.stage3->worktree.utf8;
    std::vector<std::vector<SectionPlan>> plans;
    plans.reserve(blocks.size());
    std::size_t picks = 0;
    for (const auto &block : blocks) {
        auto &blockPlans = plans.emplace_back();
        for (const auto &[leftScope, rightScope] : blockScopes(left, right, compare, block.left, block.right)) {
            blockPlans.push_back(sectionPlan(left, right, leftScope, rightScope));
            picks += blockPlans.back().picks;
        }
    }
    auto extraPlans = sectionPlans(left, right, extra);
    picks += totalPicks(extraPlans);
    std::vector<SectionPlan *> all;
    for (auto &block : plans)
        for (auto &plan : block) all.push_back(&plan);
    for (auto &plan : extraPlans) all.push_back(&plan);
    const auto admitted = admissiblePicks(budget, snapshots);
    if (picks > admitted) picks = wholeLargest(all, picks, admitted);
    if (picks > admitted) picks = wholeBlocks(plans, blocks, picks, admitted);
    reserveMetadata(budget, picks, snapshots);
    for (std::size_t block = 0; block < blocks.size(); ++block)
        addPlans(result.blocks[block], left, right, plans[block]);
    addPlans(result.extra, left, right, extraPlans);
    return result;
}

std::vector<ChoiceTarget> choiceTargets(const FileSnapshots &snapshots, const CorrespondenceAlgorithm &compare,
                                        MetadataBudget budget)
{
    return sectionChoices(snapshots, candidateSections(snapshots, compare), budget);
}

std::vector<ChoiceTarget> sectionTargets(const FileSnapshots &snapshots, ByteRange left, ByteRange right)
{
    std::vector<ChoiceTarget> result;
    if (snapshots.stage2 && snapshots.stage3)
        addSections(result, snapshots.stage2->worktree.utf8, snapshots.stage3->worktree.utf8, left, right);
    return result;
}

bool scopeDecisions(const ChoiceTarget &target)
{
    const auto &scope = target.source;
    return target.scope == ChoiceScope::Section
        && (scope.range.begin == scope.range.end
            || (target.decisions.size() == 1 && target.decisions.front() == wholeId(scope.side, scope.range)));
}

std::set<std::string> baseConflicts(const FileSnapshots &snapshots, const std::vector<ChoiceTarget> &targets,
                                    const CorrespondenceAlgorithm &compare)
{
    std::set<std::string> result;
    if (!snapshots.earlier || !snapshots.stage2 || !snapshots.stage3) {
        for (const auto &target : targets) result.insert(target.section);
        return result;
    }
    const auto &earlier = snapshots.earlier->worktree.utf8;
    const auto left = compare.compare(earlier, snapshots.stage2->worktree.utf8);
    const auto right = compare.compare(earlier, snapshots.stage3->worktree.utf8);
    // A section is Git's when one of its two scopes repeats the earlier text.
    std::set<std::string> unchanged;
    for (const auto &target : targets)
        if (target.scope == ChoiceScope::Section
            && !changed(target.source.side == SourceSide::Stage2 ? left : right, target.source.range))
            unchanged.insert(target.section);
    for (const auto &target : targets)
        if (!unchanged.contains(target.section)) result.insert(target.section);
    return result;
}

ChoiceCatalogue::ChoiceCatalogue(std::vector<ChoiceTarget> targets) : targets_(std::move(targets))
{
    for (std::size_t i = 0; i < targets_.size(); ++i) {
        const auto &target = targets_[i];
        byContribution_.emplace(target.source.contributionId, i);
        if (target.scope == ChoiceScope::Section) sections_[target.section].emplace(target.source.side, i);
    }
}

const ChoiceTarget *ChoiceCatalogue::find(const std::string &contributionId) const noexcept
{
    const auto found = byContribution_.find(contributionId);
    return found == byContribution_.end() ? nullptr : &targets_[found->second];
}

const ChoiceTarget *ChoiceCatalogue::section(const std::string &section, SourceSide side) const noexcept
{
    const auto found = sections_.find(section);
    if (found == sections_.end()) return nullptr;
    const auto target = found->second.find(side);
    return target == found->second.end() ? nullptr : &targets_[target->second];
}

const ChoiceTarget *ChoiceCatalogue::opposite(const ChoiceTarget &target) const noexcept
{
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3})
        if (side != target.source.side)
            if (const auto *found = section(target.section, side)) return found;
    return nullptr;
}

}

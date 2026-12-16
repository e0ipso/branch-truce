// The choice catalogue lists the source scopes a user can accept or ignore.
#pragma once

#include "Correspondence.h"
#include "FileSnapshot.h"
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace branch_truce {

enum class ChoiceScope { Line, Section };

struct ChoiceTarget {
    SourceAnchor source;
    ChoiceScope scope;
    std::string section;
    std::vector<std::string> decisions;
    bool operator==(const ChoiceTarget &) const = default;
};

// Stable, immutable source scopes. A section groups the differing passages
// between the two captured sides; its line decisions are shared with line
// picks. `compare` aligns the left side with the right side. These are the
// candidates: a session keeps only the sections Git left in conflict. A launch
// marker block that no candidate fills gets a derived section, and a candidate
// whose scope clashes with the derived one is superseded.
[[nodiscard]] std::vector<ChoiceTarget>
choiceTargets(const FileSnapshots &snapshots, const CorrespondenceAlgorithm &compare, MetadataBudget budget = {});

// The section scopes of the candidates, without their line picks: one scope
// of each side for every passage where the two sides differ. An empty scope
// holds its one decision ID. A launch binds these to find the sections Git
// left in conflict, so a file with many changes that Git merged cleanly needs
// no line metadata for them. Throws std::length_error past `budget`.
[[nodiscard]] std::vector<ChoiceTarget>
candidateSections(const FileSnapshots &snapshots, const CorrespondenceAlgorithm &compare, MetadataBudget budget = {});

// Same as candidateSections(), retaining only differing passages for which
// `keep(leftRange, rightRange)` returns true, before reserving metadata.
[[nodiscard]] std::vector<ChoiceTarget> filteredCandidateSections(const FileSnapshots &snapshots,
                                                                  const CorrespondenceAlgorithm &compare,
                                                                  const std::function<bool(ByteRange, ByteRange)> &keep,
                                                                  MetadataBudget budget = {});

// The candidate sections of one conflict marker block whose left region Git
// copied from `left`, a range of the left side, and whose right region from
// `right`, a range of the right side: the section scopes of each passage where
// the two regions differ, as candidateSections() gives them for whole sides.
// Regions without a difference are one section of both ranges. A block places
// an empty scope only strictly inside its region, so a section with a scope
// empty at an edge of a nonempty region joins the next section inward, with
// the lines both share between them, or becomes both whole ranges without
// one. Only the regions are compared, so a block costs its own lines, whatever
// Git merged around it. The ranges must lie on line boundaries of their sides.
[[nodiscard]] std::vector<ChoiceTarget> blockCandidates(const FileSnapshots &snapshots,
                                                        const CorrespondenceAlgorithm &compare, ByteRange left,
                                                        ByteRange right);

// The full targets of `sections`, section scopes as candidateSections() gives
// them, in their order: the same targets and IDs that choiceTargets() gives
// those sections. When the line picks of every section do not fit `budget`,
// the sections with the most lines get whole scopes instead, largest first,
// until the rest fit: each side of such a section has one decision for all
// of its lines and no line picks. Throws std::length_error when even that
// does not fit, and std::invalid_argument when a section lacks the scope of
// a side.
[[nodiscard]] std::vector<ChoiceTarget>
sectionChoices(const FileSnapshots &snapshots, const std::vector<ChoiceTarget> &sections, MetadataBudget budget = {});

// The source ranges of one conflict marker block: the ranges Git copied its
// left and right regions from.
struct BlockRegions {
    ByteRange left;
    ByteRange right;
};

// The full targets produced by blockSectionChoices(): one target list per
// block, plus any extra non-block sections budgeted alongside them.
struct BlockChoices {
    std::vector<std::vector<ChoiceTarget>> blocks;
    std::vector<ChoiceTarget> extra;
};

// The full targets of the sections of `blocks` (computed directly from their
// regions as blockCandidates() computes them) together with any `extra`
// section scopes, sharing one `budget`. When the line picks of every section
// do not fit `budget`, the sections with the most lines get whole scopes
// instead, largest first. When even whole scopes do not fit, the blocks with
// the most sections each become one section of their whole regions, most
// sections first, until the rest fit. Throws std::length_error when even that
// does not fit, and std::invalid_argument when an extra section lacks the
// scope of a side.
[[nodiscard]] BlockChoices blockSectionChoices(const FileSnapshots &snapshots, const CorrespondenceAlgorithm &compare,
                                               const std::vector<BlockRegions> &blocks,
                                               const std::vector<ChoiceTarget> &extra = {}, MetadataBudget budget = {});

// The targets of one section whose left scope is `left`, a range of the left
// side, and whose right scope is `right`, a range of the right side. A launch
// derives the section of a marker block this way, from the source ranges that
// Git copied into the block's ours and theirs regions. Each
// side's section scope comes first and its line picks follow it, left side
// first. The IDs are the ones choiceTargets() gives a section of the same
// ranges. Without both sides captured there are none. The ranges must lie on
// character boundaries of their sides.
[[nodiscard]] std::vector<ChoiceTarget> sectionTargets(const FileSnapshots &snapshots, ByteRange left, ByteRange right);

// Whether the decisions of `target` are anchored at its own scope instead of
// at line picks: the one decision of an empty scope, or of a whole scope that
// sectionChoices() gave a section too large for line picks.
[[nodiscard]] bool scopeDecisions(const ChoiceTarget &target);

// The sections of `targets` where both sides differ from the earlier version,
// which a merge cannot take from one side. Without an earlier capture (add/add)
// every section. `compare` aligns the earlier version with each side.
[[nodiscard]] std::set<std::string> baseConflicts(const FileSnapshots &snapshots,
                                                  const std::vector<ChoiceTarget> &targets,
                                                  const CorrespondenceAlgorithm &compare);

// The targets of one file, indexed once so lookups by contribution or by
// section do not scan the whole list.
class ChoiceCatalogue {
public:
    ChoiceCatalogue() = default;
    explicit ChoiceCatalogue(std::vector<ChoiceTarget> targets);

    [[nodiscard]] const std::vector<ChoiceTarget> &targets() const noexcept { return targets_; }
    [[nodiscard]] const ChoiceTarget *find(const std::string &contributionId) const noexcept;
    // The section scope of `side` in `section`, or nullptr.
    [[nodiscard]] const ChoiceTarget *section(const std::string &section, SourceSide side) const noexcept;
    // The section scope across from `target`: the other side's scope of its section.
    [[nodiscard]] const ChoiceTarget *opposite(const ChoiceTarget &target) const noexcept;

private:
    std::vector<ChoiceTarget> targets_;
    std::map<std::string, std::size_t, std::less<>> byContribution_;
    std::map<std::string, std::map<SourceSide, std::size_t>, std::less<>> sections_;
};

}

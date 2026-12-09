// The choice catalogue lists the source scopes a user can accept or ignore.
#pragma once

#include "Correspondence.h"
#include "FileSnapshot.h"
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
// candidates: a session keeps only the sections Git left in conflict.
[[nodiscard]] std::vector<ChoiceTarget>
choiceTargets(const FileSnapshots &snapshots, const CorrespondenceAlgorithm &compare, MetadataBudget budget = {});

// The sections of `targets` where both sides differ from the earlier version,
// which a merge cannot take from one side. Without an earlier capture (add/add)
// every section. `compare` aligns the earlier version with each side.
[[nodiscard]] std::set<std::string> baseConflicts(const FileSnapshots &snapshots,
                                                  const std::vector<ChoiceTarget> &targets,
                                                  const CorrespondenceAlgorithm &compare);

// The scopes of each exact change one side made against an available earlier
// capture that no change of the other side competes with: the earlier range,
// then the side's range. Nothing chooses or decides them. Kept only for
// recovery: the removed non-conflicting batches applied these changes, and an
// edit inside one flags its anchor as hand edited, so recovery records name
// these anchor IDs. A launch binds them so that such records still restore.
// `compare` aligns the earlier version with each side.
[[nodiscard]] std::vector<SourceAnchor> recordedChangeScopes(const FileSnapshots &snapshots,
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

// Exact line correspondence aligns two texts by their lines, keeping only matches every optimal alignment shares.
#pragma once

#include "Correspondence.h"
#include <string_view>
#include <vector>

namespace branch_truce {

// Exact line LCS, retaining only matches shared by every optimal alignment.
// Linear-space Myers runs first. Its work grows with the lines the texts
// change, so up to sqrt(kMaxAlignmentCells) changed lines align at any length
// up to kMaxIndexedLines. When the changed-line count passes its cap or its work
// budget, a banded Hirschberg runs if its band cost is within
// kMaxAlignmentCells. Both give the same passages. Texts over
// kMaxIndexedLines are one Ambiguous passage. Texts that neither path can
// align within its limit split at lines unique to both, as patience diff
// does. The parts share the limits of one exact alignment, and only the parts
// that still cannot align are Ambiguous. For a whole pair Myers' cap also
// scales down with the changed lines, and the split it then takes is refined
// around each change to match the fixed cap. See
// Correspondence.md for the cost, conservative range policy and evidence.
// Called directly, it also rejects text outside the contract's inputs with
// std::invalid_argument.
class ExactLineCorrespondence final : public CorrespondenceAlgorithm {
public:
    [[nodiscard]] std::vector<Passage> compare(std::string_view source, std::string_view result) const override;
    [[nodiscard]] std::size_t cost(std::string_view source, std::string_view result) const override;
    [[nodiscard]] std::string_view identity() const noexcept override { return "exact-line/6"; }
};

}

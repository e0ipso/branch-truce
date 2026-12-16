// The line alignment paths behind ExactLineCorrespondence, callable one at a time.
#pragma once
#include "../Correspondence.h"
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace branch_truce::detail {
// Passages from the banded Hirschberg boundary paths. It has no work limit of
// its own: ExactLineCorrespondence runs it only when its band cost is within
// kMaxAlignmentCells.
std::vector<Passage> hirschbergPassages(std::string_view source, std::string_view result);

// The same passages from Myers' first and last optimal paths, or nullopt when
// the changed-line count passes its cap, the search passes its work budget, or
// a text is over kMaxIndexedLines.
std::optional<std::vector<Passage>> myersPassages(std::string_view source, std::string_view result);

// The unique-line split, whose parts share `myersWork` units of Myers' work
// and `bandCells` band cost cells. Parts left over once one is spent, and
// that the other cannot align, are Ambiguous. compare() splits a pair that
// neither path above aligns, with the limits one exact alignment has.
std::vector<Passage> splitPassages(std::string_view source, std::string_view result, std::uint64_t myersWork,
                                   std::uint64_t bandCells);
}

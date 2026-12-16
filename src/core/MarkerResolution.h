// Marker resolution ties conflict-marker blocks to choice sections and plans the edits that remove them.
#pragma once

#include "ChoiceCatalogue.h"
#include "ConflictMarkers.h"
#include "Correspondence.h"
#include "Draft.h"
#include <algorithm>
#include <compare>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace branch_truce {

// Everything in a block except its two side regions. A hand edit to any of it
// leaves a frame that no launch block has.
struct BlockFrame {
    std::string begin;
    // The base region including its ||||||| line, empty without one.
    std::string base;
    std::string separator;
    std::string end;
    auto operator<=>(const BlockFrame &) const = default;
};
using LaunchFrames = std::set<BlockFrame>;

// A complete conflict-marker block and the choice sections it encloses, in
// text order. Either the two source scopes of one section fill its side
// regions, or each side region holds one scope of every section, in the same
// order, around lines both sides share.
struct MarkerSection {
    MarkerRange block;
    std::vector<std::string> sections;
    [[nodiscard]] bool encloses(const std::string &section) const
    {
        return std::find(sections.begin(), sections.end(), section) != sections.end();
    }
    bool operator==(const MarkerSection &) const = default;
};

// Text a choice deletes to resolve a marker section, leaving `anchor` empty,
// or a whole block it rebuilds from the text its sections keep.
struct MarkerEdit {
    ByteRange range;
    std::string anchor;
    std::optional<std::vector<KeptSpan>> rebuilt;
};

// Conflict-marker blocks and orphan marker lines in a result. Git copies both
// sides' text into the result and adds only the marker lines, so a line the
// mapping shows equal to a captured side is content. The earlier version
// reaches the result only in diff3 base regions, so its passages count only
// there. Where it aligns ambiguously, the right side's passages, the earlier
// and right texts Git copied around its separator, and the launch blocks'
// base regions show which separator line Git wrote. Without a mapping the
// plain scan applies.
[[nodiscard]] MarkerScan resultMarkers(std::string_view text, std::size_t markerSize, const CorrespondenceMap *mapping,
                                       const LaunchFrames *launch = nullptr);

// The frames of a scan's complete blocks.
[[nodiscard]] LaunchFrames launchFrames(std::string_view text, const MarkerScan &scan);

// Where the result Git launched puts each choice section against its complete
// conflict blocks. A section with a mapped scope in a block is inside. A
// section with a mapped nonempty scope and none in a block is outside: Git
// merged it. A mapped empty scope proves only a place inside a side region.
// Without a complete block, no section is placed.
struct SectionPlacement {
    std::set<std::string> inside;
    std::set<std::string> outside;
};
[[nodiscard]] SectionPlacement placeSections(const std::vector<ChoiceTarget> &targets, const CorrespondenceMap &mapping,
                                             const MarkerScan &scan);

// Git writes each side's text once per block, so the launch result without
// the marker lines and the other regions holds one side's text. A side whose
// identical lines leave anchors ambiguous in the whole result can still map
// them there. Orphan marker lines are no side's text, so the view leaves them
// out too. An orphan line inside a block makes Git's separator uncertain, so
// the view leaves out that whole block, and its text maps no anchor.
// `scan`, when given, is resultMarkers(text, markerSize, &mapping).
void settleLaunchAnchors(CorrespondenceMap &mapping, std::string_view text, std::size_t markerSize,
                         const MarkerScan *scan = nullptr);

// Places the anchors that `ids` names in the same side views, whatever their
// state (see CorrespondenceMap::place), and leaves every other anchor as it
// is. `scan` is resultMarkers() of mapping.text(), the launch result.
void placeLaunchAnchors(CorrespondenceMap &mapping, const MarkerScan &scan, const std::set<std::string> &ids);

// Where Git copied each launch block's region of `side` from, in block order:
// the bytes of that side's source the region holds, without a line ending Git
// added at the end of the text. Git copies a side's conflicting text into that
// side's region only, so one comparison sets the source against the launch
// result in which every block keeps only that region, as settleLaunchAnchors
// does. A region gets a range only where that comparison maps all of it to
// unchanged source text, and an empty region only where it has one source
// position. A nonempty region that comparison cannot place, such as repeated
// text, still gets the one place where its text occurs in the source on line
// boundaries between the ranges of the blocks around it. The view leaves out
// orphan marker lines, as settleLaunchAnchors does. A region that differs from
// its source, a block that holds an orphan marker line and the earlier version
// give no range. `scan`
// is resultMarkers() of mapping.text(), the launch result. Throws only
// std::bad_alloc.
[[nodiscard]] std::vector<std::optional<ByteRange>> launchRegionSources(const CorrespondenceMap &mapping,
                                                                        const MarkerScan &scan, SourceSide side);

// One launch block region of a side: where it is in the launch result,
// without a line ending Git added, and the source range Git copied it from.
// The two hold the same text.
struct RegionSource {
    ByteRange region;
    ByteRange source;
};

// launchRegionSources() with the region each source range was found for.
[[nodiscard]] std::vector<std::optional<RegionSource>> launchRegions(const CorrespondenceMap &mapping,
                                                                     const MarkerScan &scan, SourceSide side);

// Ties the blocks of one file's results to its choice sections and plans the
// edits that resolve them. It holds references, so it lives only as long as a
// single command.
class MarkerPlanner {
public:
    MarkerPlanner(const ChoiceCatalogue &choices, const LaunchFrames &launch, std::size_t markerSize) noexcept
        : choices_(choices), launch_(launch), markerSize_(markerSize)
    {}

    [[nodiscard]] const LaunchFrames &frames() const noexcept { return launch_; }
    [[nodiscard]] std::size_t markerSize() const noexcept { return markerSize_; }

    // The marker sections of `text`. A block whose marker lines or base text
    // no launch block has is orphaned. `scan`, when given, is the scan of `text`.
    [[nodiscard]] std::vector<MarkerSection> sections(std::string_view text, const CorrespondenceMap &mapping,
                                                      const MarkerScan *scan = nullptr) const;

    // For each marker section the decided contributions touch, once all of
    // its contributions are decided and each of its sections has one
    // accepted: the marker lines, base text and ignored text to delete, each
    // with the anchor that keeps its empty range, last range first. Text both
    // sides share around a section stays once. Placed blocks with several
    // sections (or many ignored line cuts) are rebuilt in one edit from their
    // kept text and one copy of the shared lines, in section order and
    // respecting right-first combinations. A section whose ignored text holds
    // other work keeps all.
    // `sections` are the marker sections of draft.text: sections() of it, or
    // the sections of the text before a command with their blocks moved by
    // the command's edits. The caller lists them once.
    [[nodiscard]] std::vector<MarkerEdit> edits(const Draft &draft, const CorrespondenceMap &mapping,
                                                const std::map<std::string, Decision> &decided,
                                                const std::vector<MarkerSection> &sections) const;

private:
    const ChoiceCatalogue &choices_;
    const LaunchFrames &launch_;
    std::size_t markerSize_;
};

}

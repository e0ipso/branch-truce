// Passage correspondence maps captured source ranges to one revision of the editable result.
#pragma once

#include "ByteRanges.h"
#include "FileSnapshot.h"
#include "ResourceLimits.h"
#include "RevisionId.h"
#include "Utf8.h"
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace branch_truce {

enum class InsertionAffinity { Before, After };
enum class PassageKind { Equal, Changed, SourceOnly, ResultOnly, Ambiguous };

struct Passage {
    ByteRange source;
    ByteRange result;
    PassageKind kind;
    bool operator==(const Passage &) const = default;
};

// Aligns a source text with a result text. CorrespondenceMap, the choice
// catalogue and FileSession call it through this interface, so a session can
// be given another implementation.
//
// The contract every implementation keeps:
// - compare is called only with valid UTF-8 inside the text envelope of
//   ResourceLimits.h. CorrespondenceMap and FileSession check both first.
// - The passages partition both texts completely and in order: each starts
//   where the previous one ended, and the last ends at each text's end.
// - An Equal passage covers identical bytes on both sides. Exact alignment
//   marks ties where equally good alignments disagree as Ambiguous, never a
//   guess; when a pair exceeds exact alignment limits and splits at lines
//   unique to both texts, split Equal passages pair only unique lines shared
//   by every longest common order of those unique lines.
// - compare is deterministic, keeps no state between calls and may run on
//   several threads at once.
// - It fails only by throwing std::bad_alloc.
// - cost() is a linear-time admission estimate of the work compare spends on
//   the same texts, at most the product of their line counts. Callers charge
//   it to a budget several comparisons share before calling compare. An
//   implementation may limit its own work inside compare and return one
//   Ambiguous passage when it passes that limit. The default, the product of
//   the line counts, still satisfies this.
// - identity() names it. Choice and decision IDs come from the passages it
//   returns, so recovery journals record the name and replay refuses a
//   journal another algorithm wrote. Two implementations, or two versions of
//   one, that can return different passages for the same texts have
//   different names.
class CorrespondenceAlgorithm {
public:
    virtual ~CorrespondenceAlgorithm() = default;
    [[nodiscard]] virtual std::vector<Passage> compare(std::string_view source, std::string_view result) const = 0;
    [[nodiscard]] virtual std::size_t cost(std::string_view source, std::string_view result) const;
    [[nodiscard]] virtual std::string_view identity() const noexcept = 0;
};

// Throws std::invalid_argument unless `text` is valid UTF-8 inside the text
// envelope: the input contract above.
void requireComparable(std::string_view text);

struct SourceAnchor {
    std::string contributionId;
    SourceSide side;
    ByteRange range;
    // A nonempty range excludes insertions at either edge. An empty range
    // follows this affinity when text is inserted at its exact position.
    InsertionAffinity affinity = InsertionAffinity::After;
    bool operator==(const SourceAnchor &) const = default;
};

enum class AnchorState { Mapped, Ambiguous, Invalidated };
struct AnchorOrigin {
    std::string sessionId;
    std::string path;
    std::string sourceObjectId;
    bool operator==(const AnchorOrigin &) const = default;
};
struct ResultAnchor {
    AnchorOrigin origin;
    SourceAnchor source;
    RevisionId revision;
    AnchorState state;
    // Absent when unsafe. The immutable source range remains navigable.
    std::optional<ByteRange> result;
    // The range may hold work other than its source, from launch or a later
    // edit, so replacing it needs confirmation.
    bool manualOverlap = false;
    // Only editor changes inside the range set this. A choice that replaces
    // the whole range clears it.
    bool handEdited = false;
    bool operator==(const ResultAnchor &) const = default;
};

struct ResultEdit {
    ByteRange range;
    std::string replacement;
    bool operator==(const ResultEdit &) const = default;
};

// When an edited map aligns its sources with the new text again: at once, or
// later through realigned(), so the caller can do that work on another thread.
enum class Realignment { Now, Deferred };

// Part of a range a choice rebuilds: `span` without the `dropped` ranges inside
// it, which are disjoint and in text order.
struct KeptSpan {
    ByteRange span;
    std::vector<ByteRange> dropped;
    bool operator==(const KeptSpan &) const = default;
};

// A value snapshot, stored with its result transaction. Recomputing passage
// navigation never reattaches an issued anchor by searching for similar text.
//
// Every text it aligns is checked against the algorithm's input contract
// first; a text outside it throws std::invalid_argument before the algorithm
// runs. A map is immutable once built, bound and settled: copies share its
// source texts, and const members may run on several threads at once.
class CorrespondenceMap {
public:
    // Aligns each captured source with `result` through `algorithm`. The map
    // shares `sources` instead of copying their text.
    CorrespondenceMap(RevisionId revision, std::shared_ptr<const FileSnapshots> sources, std::string result,
                      std::shared_ptr<const CorrespondenceAlgorithm> algorithm);

    // Conservative retained allocation estimate; shared line indexes count per map.
    [[nodiscard]] std::size_t retainedBytes() const noexcept;
    [[nodiscard]] RevisionId revision() const noexcept { return revision_; }
    [[nodiscard]] const std::string &text() const noexcept { return text_; }
    // nullptr means unavailable; a present empty source has an alignment.
    [[nodiscard]] const std::vector<Passage> *passages(SourceSide side) const noexcept;
    // The source text those passages align, or nullptr when unavailable.
    [[nodiscard]] const std::string *source(SourceSide side) const noexcept;
    [[nodiscard]] const ResultAnchor *anchor(const std::string &id) const noexcept;
    // Invalid scopes return false; metadata admission throws std::length_error
    // before copying identifiers or allocating the result line index.
    [[nodiscard]] bool bind(const SourceAnchor &source);
    // Removes the anchor `id` and gives back the metadata its bind() took. A
    // launch binds candidate scopes before it knows which of them its choices
    // keep. An unknown ID changes nothing.
    void unbind(const std::string &id) noexcept;
    [[nodiscard]] std::size_t anchorCount() const noexcept { return anchors_.size(); }
    // Git copies a side's text of a conflict into that side's region only, so
    // the marker lines, base text and other side regions, passed as `dropped`,
    // hold none of it. Each ambiguous anchor of `side` is mapped where every
    // optimal alignment of its source with the result without them agrees, if
    // its range lies inside one stretch of kept text. An empty range at the
    // edge of dropped text stays ambiguous. With `exact`, a mapped anchor
    // whose result text differs from its source also moves where the kept
    // text holds its source unchanged: dropping a line ending Git added can
    // leave the side's text exactly as captured.
    void settle(SourceSide side, const std::vector<ByteRange> &dropped, bool exact = false);
    // Settles the anchors of `side` that `ids` names, whatever their state,
    // and no other anchor. An ambiguous one maps as settle() maps it. A mapped
    // one moves only where the kept text holds its source unchanged. An empty
    // one at a point where two `dropped` ranges meet, and no other pair meets,
    // maps to that point. A launch binds the scopes of a conflict block's
    // regions through the whole result, where the other region can hold the
    // same lines, and an empty region lies between the dropped text around it.
    // Throws as settle() does.
    void place(SourceSide side, const std::vector<ByteRange> &dropped, const std::set<std::string> &ids);
    // Maps the anchor `id` to `result`, a range of the result that holds the
    // anchor's source text unchanged, such as part of a launch block region
    // that Git copied verbatim from the anchor's side. No alignment is needed,
    // so repeated text cannot leave it ambiguous. False, changing nothing, for
    // an unknown ID or a range whose text differs from the anchor's source.
    bool pin(const std::string &id, ByteRange result);
    // Where each of `ranges`, result text outside `dropped`, came from in the
    // source of `side`. The source is compared with the result without
    // `dropped`, as settle() does. A range gets a source range only where
    // every optimal alignment agrees and the source holds its text unchanged.
    // An empty range must have one source position. Any other range, and every
    // range of an unavailable source, gets none. Like settle(), it throws
    // std::invalid_argument when `dropped` ranges overlap or split a
    // character, and otherwise only std::bad_alloc.
    [[nodiscard]] std::vector<std::optional<ByteRange>> located(SourceSide side, const std::vector<ByteRange> &dropped,
                                                                const std::vector<ByteRange> &ranges) const;
    [[nodiscard]] CorrespondenceMap atRevision(RevisionId revision) const;
    // Consumes an unpublished candidate; copy an immutable map explicitly.
    // The map after `edit`. Its anchors, hand edits and text follow the edit
    // at once. With Realignment::Deferred the passages are provisional
    // instead of aligned again: those before and after the edited lines keep
    // their alignment, shifted, and the edited lines with every passage they
    // touch become one Ambiguous passage. That costs time in proportion to the
    // passages, not to the product of line counts.
    [[nodiscard]] CorrespondenceMap edited(RevisionId revision, const ResultEdit &edit, bool manual = true,
                                           const std::string &selectedAnchor = {},
                                           Realignment realignment = Realignment::Now) &&;
    // False while the passages are provisional, after a deferred edit.
    [[nodiscard]] bool aligned() const noexcept { return aligned_; }
    // This map with every source aligned with its text again: the map a
    // Realignment::Now edit would have built. Const and pure, so a worker
    // thread may run it while others read this map. Throws std::bad_alloc.
    [[nodiscard]] CorrespondenceMap realigned() const;
    // Whether `other` is this map with its passages aligned again: the same
    // revision, text, anchors and hand edits.
    [[nodiscard]] bool sameAnchors(const CorrespondenceMap &other) const;
    // A choice that replaces `range` with the text its `spans` keep, in the
    // given order. An anchor inside a span keeps its place in that span's text,
    // and one on exactly a dropped range is left empty where that range was.
    // Any other anchor inside `range` or across its edges is invalidated.
    [[nodiscard]] CorrespondenceMap rebuilt(RevisionId revision, ByteRange range, const std::vector<KeptSpan> &spans,
                                            Realignment realignment = Realignment::Now) &&;
    // Whole-buffer editor updates lack an edit location. Transform only where
    // every optimal old-to-new alignment agrees, otherwise retain ambiguity.
    // A whole-file command passes manual false and clears every hand edit.
    [[nodiscard]] CorrespondenceMap recomputed(RevisionId revision, std::string text, bool manual = true) const;
    [[nodiscard]] std::set<std::string> handEditedAnchors() const;
    // Recovery replays whole drafts, which cannot tell typing from a choice,
    // so it restores the recorded flags. False if an anchor is unknown.
    [[nodiscard]] bool restoreHandEdits(const std::set<std::string> &anchors);
    // The result text editor changes wrote, inside choice regions or not, in
    // text order. Ranges neither overlap nor touch, and an empty one is where
    // text was deleted. A choice drops the text it replaces from them, and a
    // whole-file command clears them.
    [[nodiscard]] const std::vector<ByteRange> &handEditedRanges() const noexcept { return handEditedRanges_; }
    // Recovery restores the recorded ranges, as it does the anchor flags.
    // False unless they are in that form on character boundaries of text().
    [[nodiscard]] bool restoreHandEditedRanges(std::vector<ByteRange> ranges);

private:
    void align(std::size_t cells = kMaxAlignmentCells);
    // The metadata bytes one anchor of `captured` with this ID takes.
    [[nodiscard]] std::size_t anchorBytes(const std::string &id, const SourceSnapshot &captured) const noexcept;
    // settle() without `ids`, place() with them.
    void settleAnchors(SourceSide side, const std::vector<ByteRange> &dropped, bool exact,
                       const std::set<std::string> *ids);
    // Provisional passages after `edit` replaced its range of the old text with
    // `inserted` bytes.
    void shiftPassages(std::string_view old, ByteRange edit, std::size_t inserted);
    RevisionId revision_;
    std::shared_ptr<const FileSnapshots> sources_;
    std::shared_ptr<const CorrespondenceAlgorithm> algorithm_;
    std::string text_;
    std::map<SourceSide, std::vector<Passage>> passages_;
    // Line starts that pair lines inside changed passages when binding. The
    // result's are built by the first bind at a text and dropped by align().
    std::shared_ptr<const std::map<SourceSide, std::vector<std::size_t>>> sourceLines_;
    std::shared_ptr<const std::vector<std::size_t>> resultLines_;
    std::map<std::string, ResultAnchor> anchors_;
    MetadataBudget anchorBudget_;
    std::vector<ByteRange> handEditedRanges_;
    bool aligned_ = true;
};

}

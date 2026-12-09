// Session state keeps result revisions, decisions and undo history separate from immutable sources.
#include "ExactLineCorrespondence.h"
#include "ResourceLimits.h"
#include "SessionCheckpoint.h"

#include <algorithm>
#include <limits>
#include <map>
#include <new>
#include <ranges>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace branch_truce {
namespace {
// Undecided decisions of Git's conflicts. A decision a recovery record kept
// for a section Git merged never counts; any other recorded key keeps its status.
std::size_t undecidedCount(const Draft &draft, const DecisionIds &merged)
{
    return static_cast<std::size_t>(
        std::count_if(draft.decisions.begin(), draft.decisions.end(), [&](const auto &entry) {
            return entry.second.value == DecisionValue::Undecided && !merged.contains(entry.first);
        }));
}

bool editableSources(const FileSnapshots &snapshots) noexcept
{
    for (const auto *source : {&snapshots.earlier, &snapshots.stage2, &snapshots.stage3})
        if (*source && !editableText((*source)->worktree.utf8)) return false;
    return true;
}

// Only an accepted contribution has a place in a combination order.
bool validDecisions(const std::map<std::string, Decision> &decisions, MetadataBudget &budget)
{
    if (decisions.size() > budget.entries) return false;
    return std::all_of(decisions.begin(), decisions.end(), [&](const auto &entry) {
        return budget.take(1, sizeof(entry) + 4 * sizeof(void *) + entry.first.size())
            && (!entry.second.order || entry.second.value == DecisionValue::Accepted);
    });
}

bool validDecisions(const std::map<std::string, Decision> &decisions)
{
    MetadataBudget budget;
    return validDecisions(decisions, budget);
}

// The first of the result and the captured sources that is over the text
// envelope. The result is held back whatever an adapter decided about it.
std::optional<LoadFailure> textOverEnvelope(std::string_view result, const FileSnapshots *snapshots)
{
    if (const auto assessment = assessText(result); assessment.limit != TextLimit::Within)
        return LoadFailure{LoadFailureReason::TextTooLarge, assessment};
    if (!snapshots) return std::nullopt;
    for (const auto *source : {&snapshots->earlier, &snapshots->stage2, &snapshots->stage3})
        if (const auto assessment = *source ? assessText((*source)->worktree.utf8) : TextAssessment{};
            assessment.limit != TextLimit::Within)
            return LoadFailure{LoadFailureReason::TextTooLarge, assessment};
    return std::nullopt;
}

std::size_t sourceLines(const FileSnapshots &snapshots, std::string_view result)
{
    std::size_t lines = lineCount(result);
    for (const auto *source : {&snapshots.earlier, &snapshots.stage2, &snapshots.stage3})
        if (*source) lines = std::max(lines, lineCount((*source)->worktree.utf8));
    return lines;
}

// The anchors of every candidate choice and recorded change scope, bound to
// the launch mapping. Sections Git merged keep their anchors, so recovery
// records that flagged them as hand edited still restore; the recorded change
// scopes are bound for that reason only. Empty deletions have a section
// control and one decision, without pretending that deleting several lines is
// a line pick.
void bindTargets(CorrespondenceMap &mapping, const std::vector<ChoiceTarget> &choices,
                 const std::vector<SourceAnchor> &recorded)
{
    for (const auto &target : choices) {
        if (!mapping.bind(target.source)) throw std::invalid_argument("Invalid choice scope");
        if (target.source.range.begin != target.source.range.end) continue;
        for (const auto &id : target.decisions) {
            auto source = target.source;
            source.contributionId = id;
            if (!mapping.bind(source)) throw std::invalid_argument("Invalid deletion scope");
        }
    }
    for (const auto &scope : recorded)
        if (!mapping.bind(scope)) throw std::invalid_argument("Invalid recorded change scope");
}

const ResultAnchor *targetOf(const EditingCommand &command, ByteRange range)
{
    const auto found = std::find_if(command.targets.begin(), command.targets.end(),
                                    [&](const auto &anchor) { return anchor.result == range; });
    return found == command.targets.end() ? nullptr : &*found;
}

// Only marker lines already owned by the result can trigger automatic cleanup.
// A choice may insert marker-looking source text while passages are provisional.
MarkerScan retainedMarkers(MarkerScan scan, std::string_view text, const std::vector<const ResultEdit *> &edits)
{
    scan.orphans.clear();
    for (const auto *edit : edits) {
        const auto removed = edit->range.end - edit->range.begin;
        const auto inserted = edit->replacement.size();
        const auto before = slice(text, edit->range);
        const auto removedLines = static_cast<std::size_t>(std::count(before.begin(), before.end(), '\n'));
        const auto insertedLines =
            static_cast<std::size_t>(std::count(edit->replacement.begin(), edit->replacement.end(), '\n'));
        const auto keep = [&](MarkerLine &line) {
            if (edit->range.end <= line.bytes.begin) {
                line.bytes = {line.bytes.begin - removed + inserted, line.bytes.end - removed + inserted};
                line.line = line.line - removedLines + insertedLines;
                return true;
            }
            return edit->range.begin >= line.bytes.end;
        };
        auto retained = scan.blocks.begin();
        for (auto block : scan.blocks)
            if (keep(block.begin) && (!block.base || keep(*block.base)) && keep(block.separator) && keep(block.end))
                *retained++ = block;
        scan.blocks.erase(retained, scan.blocks.end());
    }
    return scan;
}

// The launch result's marker scan, counted against the frames of its complete
// blocks, and those frames.
struct LaunchScan {
    MarkerScan markers;
    LaunchFrames frames;
};

LaunchScan launchScan(std::string_view text, std::size_t markerSize, const CorrespondenceMap &mapping,
                      MarkerScan initial)
{
    auto frames = launchFrames(text, initial);
    const bool hasBase = std::any_of(frames.begin(), frames.end(), [](const auto &f) { return !f.base.empty(); });
    auto markers = hasBase ? resultMarkers(text, markerSize, &mapping, &frames) : std::move(initial);
    return {std::move(markers), std::move(frames)};
}

// The candidates Git left in conflict, and the decision IDs of the sections it merged.
struct LaunchChoices {
    std::vector<ChoiceTarget> conflicts;
    DecisionIds merged;
};

// A launch block decides where the launch result places a section; elsewhere,
// and in a result without blocks, a section is a conflict when both sides
// differ from the earlier version, or always without one.
LaunchChoices launchConflicts(std::vector<ChoiceTarget> targets, const FileSnapshots &snapshots,
                              const CorrespondenceAlgorithm &compare, const CorrespondenceMap &mapping,
                              const MarkerScan &scan)
{
    const auto placed = placeSections(targets, mapping, scan);
    const bool unplaced = std::any_of(targets.begin(), targets.end(), [&](const auto &target) {
        return !placed.inside.contains(target.section) && !placed.outside.contains(target.section);
    });
    const auto base = unplaced ? baseConflicts(snapshots, targets, compare) : std::set<std::string>{};
    const auto conflict = [&](const ChoiceTarget &target) {
        return placed.inside.contains(target.section)
            || (!placed.outside.contains(target.section) && base.contains(target.section));
    };
    DecisionIds merged;
    for (const auto &target : targets)
        if (!conflict(target)) merged.insert(target.decisions.begin(), target.decisions.end());
    std::erase_if(targets, [&](const auto &target) { return !conflict(target); });
    return {std::move(targets), std::move(merged)};
}

// The conflict-marker-size of a capture, or nothing when it is over the limit.
std::optional<std::size_t> capturedMarkerSize(const FileSnapshots *snapshots)
{
    if (!snapshots) return kDefaultConflictMarkerSize;
    const auto &attributes = snapshots->conversion.attributes;
    const auto attribute = attributes.find("conflict-marker-size");
    return attribute == attributes.end() ? std::optional{kDefaultConflictMarkerSize}
                                         : conflictMarkerSize(attribute->second);
}

// A marker line that no section-holding block contains, with the scan block
// it came from, if any.
struct LooseLine {
    MarkerLine line;
    std::optional<std::size_t> block;
};

// The launch block each orphan marker line came from, if any. A line of a
// block that holds no section counts as an orphan line here. `extents` holds
// the mapped result text of each launch block's sections. A block owns the
// orphan lines inside that text, and the ones that touch its edges directly or
// through other orphan lines in Git's marker order, so the begin and separator
// lines left by a deleted end marker stay with their block.
std::vector<std::optional<std::size_t>> orphanBlocks(const std::vector<LooseLine> &orphans,
                                                     const std::map<std::size_t, ByteRange> &extents)
{
    std::vector<std::optional<std::size_t>> owners(orphans.size());
    for (const auto &[block, extent] : extents) {
        for (std::size_t i = 0; i < orphans.size(); ++i)
            if (!owners[i] && orphans[i].line.bytes.begin >= extent.begin && orphans[i].line.bytes.end <= extent.end)
                owners[i] = block;
        auto edge = extent.begin;
        std::optional<MarkerKind> after;
        for (auto i = orphans.size(); i-- > 0;) {
            const auto &orphan = orphans[i].line;
            if (orphan.bytes.end > edge) continue;
            if (orphan.bytes.end < edge || owners[i] || (after && orphan.kind >= *after)) break;
            owners[i] = block;
            edge = orphan.bytes.begin;
            after = orphan.kind;
        }
        edge = extent.end;
        std::optional<MarkerKind> before;
        for (std::size_t i = 0; i < orphans.size(); ++i) {
            const auto &orphan = orphans[i].line;
            if (orphan.bytes.begin < edge) continue;
            if (orphan.bytes.begin > edge || owners[i] || (before && orphan.kind <= *before)) break;
            owners[i] = block;
            edge = orphan.bytes.end;
            before = orphan.kind;
        }
    }
    return owners;
}

// The marker lines of a scan that no section-holding block contains, in text
// order: its orphan lines and the lines of each block that holds no section.
std::vector<LooseLine> looseLines(const MarkerScan &scan, const std::set<std::size_t> &holding)
{
    std::vector<LooseLine> found;
    for (const auto &line : scan.orphans) found.push_back({line, std::nullopt});
    for (std::size_t block = 0; block < scan.blocks.size(); ++block) {
        const auto &range = scan.blocks[block];
        if (holding.contains(range.begin.bytes.begin)) continue;
        found.push_back({range.begin, block});
        if (range.base) found.push_back({*range.base, block});
        found.push_back({range.separator, block});
        found.push_back({range.end, block});
    }
    std::sort(found.begin(), found.end(),
              [](const auto &left, const auto &right) { return left.line.bytes.begin < right.line.bytes.begin; });
    return found;
}
}

FileSession::FileSession(std::string id, std::string path, Draft initial, FileLaunch options)
    : id_(std::move(id)),
      path_(std::move(path)),
      support_(options.support),
      supportDetail_(std::move(options.supportDetail)),
      algorithm_(options.algorithm ? std::move(options.algorithm) : std::make_shared<const ExactLineCorrespondence>())
{
    auto &snapshots = options.snapshots;
    if (id_.empty() || path_.empty()) throw std::invalid_argument("A file session needs an identity and path");
    if (initial.decisions.size() <= kMaxMetadataEntries)
        for (const auto &[id, decision] : initial.decisions)
            if (decision.order && decision.value != DecisionValue::Accepted)
                throw std::invalid_argument("Invalid launch decisions");
    if (snapshots) {
        if (snapshots->path != path_ || snapshots->launchResult.text.utf8 != initial.text)
            throw std::invalid_argument("Captured sources and launch result must belong to this file session");
        snapshots_ = std::make_shared<const FileSnapshots>(std::move(*snapshots));
    }
    if (!validDecisions(initial.decisions)) {
        open(launch(1, std::move(initial), Support::OutsideApp, LoadFailure{LoadFailureReason::MetadataTooLarge},
                    false));
        return;
    }
    markerSize_ = capturedMarkerSize(snapshots_.get()).value_or(kDefaultConflictMarkerSize);
    if (const auto hold = holdFor(initial.text, support_)) {
        open(launch(1, std::move(initial), hold->support, hold->failure, false));
        return;
    }
    // Only a file the app edits is aligned: its texts passed every check above.
    open(launch(1, std::move(initial), support_, std::nullopt, options.initializeChoices));
}

std::optional<FileSession::Hold> FileSession::holdFor(std::string_view text, Support support) const
{
    const bool supported = support == Support::Supported;
    if (supported && !capturedMarkerSize(snapshots_.get()))
        return Hold{Support::OutsideApp, {LoadFailureReason::MarkerSizeTooLarge}};
    if (const auto failure = textOverEnvelope(text, supported ? snapshots_.get() : nullptr))
        return Hold{Support::Unreadable, *failure};
    if (!supported) return std::nullopt;
    if (!editableText(text) || (snapshots_ && !editableSources(*snapshots_)))
        return Hold{Support::Unreadable, {LoadFailureReason::InvalidText}};
    if (snapshots_) {
        const auto lines = sourceLines(*snapshots_, text);
        if (lines > kLargeFileLines) return Hold{Support::LargeFile, {LoadFailureReason::LargeFile, {}, lines}};
    }
    return std::nullopt;
}

FileSession::Launch FileSession::launch(RevisionId revision, Draft initial, Support support,
                                        std::optional<LoadFailure> failure, bool initializeChoices) const
{
    Launch result{.support = support, .failure = failure};
    std::shared_ptr<const CorrespondenceMap> correspondence;
    std::optional<MarkerScan> scanned;
    if (support == Support::Supported && lineCount(initial.text) > kMaxIndexedLines) {
        result.support = Support::OutsideApp;
        result.failure = LoadFailure{LoadFailureReason::MetadataTooLarge};
    }
    if (result.support == Support::Supported && snapshots_) {
        try {
            auto bound = std::make_shared<CorrespondenceMap>(revision, snapshots_, initial.text, algorithm_);
            auto candidates = choiceTargets(*snapshots_, *algorithm_);
            bindTargets(*bound, candidates, recordedChangeScopes(*snapshots_, *algorithm_));
            auto initialScan = resultMarkers(initial.text, markerSize_, &*bound);
            settleLaunchAnchors(*bound, initial.text, markerSize_, &initialScan);
            // Conflicts follow the launch blocks, so they are known before any
            // decision exists and never follow later result text.
            auto launched = launchScan(initial.text, markerSize_, *bound, std::move(initialScan));
            auto split = launchConflicts(std::move(candidates), *snapshots_, *algorithm_, *bound, launched.markers);
            auto choices = std::make_shared<const ChoiceCatalogue>(std::move(split.conflicts));
            if (initializeChoices) {
                MetadataBudget budget;
                if (!validDecisions(initial.decisions, budget)) throw std::length_error("Decision metadata limit");
                for (const auto &target : choices->targets())
                    for (const auto &id : target.decisions)
                        if (!budget.take(1, sizeof(Decision) + sizeof(std::string) + 4 * sizeof(void *) + id.size()))
                            throw std::length_error("Decision metadata limit");
                auto decisions = initial.decisions;
                for (const auto &target : choices->targets())
                    for (const auto &id : target.decisions) decisions.try_emplace(id);
                if (!validDecisions(decisions)) throw std::length_error("Decision metadata limit");
                initial.decisions = std::move(decisions);
            }
            // The sections a launch block holds stay one conflict once its markers are gone.
            auto blocks = std::make_shared<SectionBlocks>();
            const auto held =
                MarkerPlanner(*choices, launched.frames, markerSize_).sections(initial.text, *bound, &launched.markers);
            for (std::size_t block = 0; block < held.size(); ++block)
                for (const auto &section : held[block].sections) blocks->try_emplace(section, block);
            result.launchBlocks = std::move(blocks);
            correspondence = std::move(bound);
            scanned = std::move(launched.markers);
            result.choices = std::move(choices);
            result.mergedDecisions = std::make_shared<const DecisionIds>(std::move(split.merged));
            result.launchFrames = std::make_shared<const LaunchFrames>(std::move(launched.frames));
        } catch (const std::length_error &) {
            result.support = Support::OutsideApp;
            result.failure = LoadFailure{LoadFailureReason::MetadataTooLarge};
        } catch (const std::bad_alloc &) {
            result.support = Support::Unreadable;
            result.failure = LoadFailure{LoadFailureReason::OutOfMemory};
        } catch (const std::exception &) {
            // The algorithm contract allows only bad_alloc and the texts were
            // checked before, so this is a defect. Hold the file back instead
            // of failing the whole session load.
            result.support = Support::Unreadable;
            result.failure = LoadFailure{LoadFailureReason::AlignmentFailed};
        }
    }
    MarkerScan scan;
    if (result.support == Support::Supported)
        scan = scanned ? std::move(*scanned) : resultMarkers(initial.text, markerSize_, nullptr);
    initial.unresolvedMarkers = scan.count();
    result.history =
        RevisionHistory(Revision{revision, revision, revision, std::move(initial), std::move(correspondence),
                                 std::make_shared<const MarkerScan>(std::move(scan))});
    return result;
}

void FileSession::open(Launch opened) noexcept
{
    support_ = opened.support;
    loadFailure_ = opened.failure;
    choices_ = std::move(opened.choices);
    mergedDecisions_ = std::move(opened.mergedDecisions);
    launchFrames_ = std::move(opened.launchFrames);
    launchBlocks_ = std::move(opened.launchBlocks);
    publication_ = PublicationState(opened.history.launchId());
    history_ = std::move(opened.history);
}

SessionCheckpoint SessionCheckpoint::capture(const FileSession &file)
{
    return {file.history_.checkpoint(), file.publication_.state_,
            file.history_.find(file.history_.launchId())->correspondence != nullptr};
}

void SessionCheckpoint::restore(FileSession &file, std::vector<RecordedRevision> revisions) &&
{
    auto checkpoint = std::move(history);
    if (!checkpoint.revisions.empty()) throw std::invalid_argument("Checkpoint already contains derived revisions");
    for (const auto &revision : revisions)
        if (!validDecisions(revision.draft.decisions)
            || ((file.support_ == Support::Supported || aligned)
                && (!editableText(revision.draft.text)
                    || !partsFit(std::array{std::string_view(revision.draft.text)}))))
            throw std::invalid_argument("Invalid checkpoint draft");
    const auto found = std::find_if(revisions.begin(), revisions.end(),
                                    [&](const auto &revision) { return revision.id == checkpoint.launch; });
    if (found == revisions.end()) throw std::invalid_argument("Missing checkpoint launch");
    auto restored = file;
    const auto support = aligned ? Support::Supported : file.support_;
    restored.open(file.launch(checkpoint.launch, found->draft, support, file.loadFailure_, false));
    if (restored.support_ != support || bool(restored.correspondence()) != aligned)
        throw std::invalid_argument("Checkpoint changed file admission");
    restored.support_ = file.support_;
    std::size_t retained = 0;
    for (auto &recorded : revisions) {
        std::shared_ptr<const CorrespondenceMap> mapping;
        if (const auto *base = restored.correspondence()) {
            auto map = base->recomputed(recorded.id, recorded.draft.text);
            if (!map.restoreHandEdits(recorded.handEdited) || !map.restoreHandEditedRanges(recorded.handEditedRanges))
                throw std::invalid_argument("Invalid checkpoint hand edits");
            mapping = std::make_shared<const CorrespondenceMap>(std::move(map));
        } else if (!recorded.handEdited.empty() || !recorded.handEditedRanges.empty()) {
            throw std::invalid_argument("Checkpoint hand edits without correspondence");
        }
        auto scan = support == Support::Supported
            ? resultMarkers(recorded.draft.text, restored.markerSize_, mapping.get(), restored.launchFrames_.get())
            : MarkerScan{};
        auto draft = std::move(recorded.draft);
        draft.unresolvedMarkers = scan.count();
        auto revision = std::make_shared<const Revision>(Revision{recorded.id, recorded.result, recorded.decisions,
                                                                  std::move(draft), std::move(mapping),
                                                                  std::make_shared<const MarkerScan>(std::move(scan))});
        const auto bytes = RevisionHistory::retainedBytes(*revision);
        if (bytes > kMaxHistoryBytes - retained) throw std::length_error("Live checkpoint history exceeds 256 MiB.");
        retained += bytes;
        checkpoint.revisions.push_back(std::move(revision));
    }
    PublicationState held;
    held.state_ = publication;
    restored.history_ = RevisionHistory::restore(std::move(checkpoint), held.held());
    restored.publication_ = PublicationState::restore(std::move(publication), restored.history_);
    file = std::move(restored);
}

FileSession::Conflicts FileSession::conflicts() const
{
    Conflicts result;
    if (support_ != Support::Supported) return result;
    const auto &scan = markers();
    auto &regions = result.regions;
    DecisionIds open;
    for (const auto &[id, decision] : current().draft.decisions)
        if (decision.value == DecisionValue::Undecided && !mergedDecisions_->contains(id)) open.insert(id);
    // A block in the current result holding a section is already one conflict.
    std::set<std::string, std::less<>> held;
    std::set<std::size_t> holding;
    if (!scan.blocks.empty())
        for (const auto &section : markerSections()) {
            held.insert(section.sections.begin(), section.sections.end());
            holding.insert(section.block.begin.bytes.begin);
            regions.push_back({section.block.begin.bytes.begin, section.block.end.bytes.end});
        }
    const auto *mapping = correspondence();
    const auto mapped = [&](const ChoiceTarget &target) -> std::optional<ByteRange> {
        const auto *anchor = mapping ? mapping->anchor(target.source.contributionId) : nullptr;
        if (!anchor || anchor->state != AnchorState::Mapped || !anchor->result) return std::nullopt;
        return *anchor->result;
    };
    const auto hull = [](ByteRange range, ByteRange more) {
        return ByteRange{std::min(range.begin, more.begin), std::max(range.end, more.end)};
    };
    const auto widen = [&](std::optional<ByteRange> &range, ByteRange more) {
        range = range ? hull(*range, more) : more;
    };
    // One conflict per launch block that no block in the current result holds,
    // or per section outside every launch block: the result text of its orphan
    // marker lines and undecided sections, or else its first undecided scope.
    struct Place {
        std::optional<ByteRange> range;
        const SourceAnchor *scope = nullptr;
    };
    std::map<std::pair<std::optional<std::size_t>, std::string>, Place> places;
    // A block holding no section, such as one joined from the markers of two
    // launch blocks, splits into marker lines that join the orphan lines.
    const auto loose = looseLines(scan, holding);
    if (!loose.empty()) {
        // Where the sections of each launch block without a current block are.
        std::map<std::size_t, ByteRange> extents;
        for (const auto &target : choices()) {
            const auto block = launchBlocks_->find(target.section);
            if (block == launchBlocks_->end() || held.contains(target.section)) continue;
            const auto range = mapped(target);
            if (!range) continue;
            if (const auto [extent, added] = extents.try_emplace(block->second, *range); !added)
                extent->second = hull(extent->second, *range);
        }
        // An orphan line with no launch block is a conflict of its own. The
        // lines of a block holding no section that no launch block owns are
        // one conflict together, the whole block when it has no owned line.
        const auto owners = orphanBlocks(loose, extents);
        std::vector<std::optional<ByteRange>> rest(scan.blocks.size());
        std::vector<bool> claimed(scan.blocks.size(), false);
        for (std::size_t i = 0; i < owners.size(); ++i) {
            const auto &bytes = loose[i].line.bytes;
            const auto from = loose[i].block;
            if (owners[i]) {
                widen(places[{owners[i], std::string{}}].range, bytes);
                if (from) claimed[*from] = true;
            } else if (from) {
                widen(rest[*from], bytes);
            } else {
                regions.push_back(bytes);
            }
        }
        for (std::size_t block = 0; block < scan.blocks.size(); ++block) {
            if (!rest[block]) continue;
            const auto &range = scan.blocks[block];
            regions.push_back(claimed[block] ? *rest[block] : ByteRange{range.begin.bytes.begin, range.end.bytes.end});
        }
    }
    if (!open.empty()) {
        for (const auto &target : choices()) {
            const bool undecided = std::any_of(target.decisions.begin(), target.decisions.end(),
                                               [&](const auto &id) { return open.contains(id); });
            if (!undecided || held.contains(target.section)) continue;
            const auto block = launchBlocks_->find(target.section);
            auto &place =
                places[block == launchBlocks_->end() ? std::pair{std::optional<std::size_t>{}, target.section}
                                                     : std::pair{std::optional{block->second}, std::string{}}];
            // The catalogue lists a section's scope before its lines.
            if (!place.scope) place.scope = &target.source;
            if (const auto range = mapped(target)) widen(place.range, *range);
        }
        for (const auto &target : choices())
            for (const auto &id : target.decisions) open.erase(id);
        result.stray = open.size();
    }
    // Orphan lines always give a place a range, so a place without one has an undecided scope.
    for (const auto &place : places | std::views::values) {
        if (place.range)
            regions.push_back(*place.range);
        else
            result.unmapped.push_back(*place.scope);
    }
    std::sort(result.unmapped.begin(), result.unmapped.end(), [](const auto &left, const auto &right) {
        return std::tie(left.range.begin, left.range.end, left.contributionId)
            < std::tie(right.range.begin, right.range.end, right.contributionId);
    });
    std::sort(regions.begin(), regions.end(), [](const auto &left, const auto &right) {
        return left.begin != right.begin ? left.begin < right.begin : left.end < right.end;
    });
    return result;
}

std::vector<ByteRange> FileSession::conflictRegions() const { return conflicts().regions; }

std::size_t FileSession::conflictCount() const { return conflicts().count(); }

std::vector<MarkerSection> FileSession::markerSections() const
{
    const auto *mapping = correspondence();
    if (!mapping) return {};
    return planner().sections(current().draft.text, *mapping, &markers());
}

Revision FileSession::successor(Draft draft, std::shared_ptr<const CorrespondenceMap> correspondence,
                                std::optional<RevisionId> next) const
{
    const auto id = next.value_or(history_.nextId());
    const auto &previous = current();
    if (!correspondence && previous.correspondence)
        correspondence = std::make_shared<const CorrespondenceMap>(previous.correspondence->recomputed(id, draft.text));
    // Counted against this revision's own passages, so replay derives the same count.
    auto scan = resultMarkers(draft.text, markerSize_, correspondence.get(), launchFrames_.get());
    draft.unresolvedMarkers = scan.count();
    // The marker count follows from the text and its passages, so it never
    // changes the decisions id, and an alignment installed later keeps it.
    return {id,
            draft.text == previous.draft.text ? previous.result : id,
            draft.decisions == previous.draft.decisions ? previous.decisions : id,
            std::move(draft),
            std::move(correspondence),
            std::make_shared<const MarkerScan>(std::move(scan))};
}

Revision FileSession::restored(const Revision &revision) const
{
    auto correspondence = revision.correspondence
        ? std::make_shared<const CorrespondenceMap>(revision.correspondence->atRevision(history_.nextId()))
        : nullptr;
    auto copy = successor(revision.draft, std::move(correspondence));
    // Restored content can still be the manually saved content. The transaction
    // identity is fresh, so restoring it never restores review.
    copy.result = revision.result;
    copy.decisions = revision.decisions;
    return copy;
}

Transition FileSession::validateDraft(RevisionId expected, const Draft &draft) const
{
    if (expected != current().id) return Transition::StaleRevision;
    if (support_ != Support::Supported) return Transition::Blocked;
    if (!partsFit(std::array{std::string_view(draft.text)})) return Transition::TextTooLarge;
    if (!editableText(draft.text)) return Transition::InvalidText;
    if (!validDecisions(draft.decisions)) return Transition::InvalidAnchor;
    return Transition::Applied;
}

Transition FileSession::replaceDraft(RevisionId expected, const Draft &draft)
{
    return withinMemory([&] {
        if (const auto refused = validateDraft(expected, draft); refused != Transition::Applied) return refused;
        // The marker count follows from the text, so a supplied count changes nothing.
        if (draft.text == current().draft.text && draft.decisions == current().draft.decisions)
            return Transition::NoChange;
        if (history_.nextId() == std::numeric_limits<RevisionId>::max()) return Transition::InvalidOutcome;
        history_.publish(successor(draft), RevisionHistory::Step::Edit);
        return Transition::Applied;
    });
}

Transition FileSession::replayDraft(RevisionId expected, const RecordedRevision &recorded)
{
    return withinMemory([&] {
        const auto &draft = recorded.draft;
        if (const auto refused = validateDraft(expected, draft); refused != Transition::Applied) return refused;
        const bool sameText = draft.text == current().draft.text;
        if (recorded.id == std::numeric_limits<RevisionId>::max() || recorded.id < history_.nextId()
            || (recorded.result != recorded.id && (!sameText || recorded.result != current().result)))
            return Transition::InvalidOutcome;
        const bool unchanged = sameText && draft.decisions == current().draft.decisions;
        std::shared_ptr<const CorrespondenceMap> mapping;
        if (const auto *now = correspondence()) {
            auto replayed = now->recomputed(recorded.id, draft.text);
            if (!replayed.restoreHandEdits(recorded.handEdited)
                || !replayed.restoreHandEditedRanges(recorded.handEditedRanges))
                return Transition::InvalidAnchor;
            // A recorded choice can change only the hand-edit flags and ranges.
            if (unchanged && replayed.handEditedAnchors() == now->handEditedAnchors()
                && replayed.handEditedRanges() == now->handEditedRanges())
                return Transition::NoChange;
            mapping = std::make_shared<const CorrespondenceMap>(std::move(replayed));
        } else if (!recorded.handEdited.empty() || !recorded.handEditedRanges.empty()) {
            return Transition::InvalidAnchor;
        } else if (unchanged) {
            return Transition::NoChange;
        }
        auto revision = successor(draft, std::move(mapping), recorded.id);
        revision.result = recorded.result;
        history_.publish(std::move(revision), RevisionHistory::Step::Edit);
        return Transition::Applied;
    });
}

Transition FileSession::editResult(RevisionId expected, const ResultEdit &edit, EditOptions options)
{
    return withinMemory([&] {
        if (expected != current().id) return Transition::StaleRevision;
        if (support_ != Support::Supported) return Transition::Blocked;
        // The stored text already holds the invariant, so only the edit is checked.
        if (!validByteRange(current().draft.text, edit.range)) return Transition::InvalidAnchor;
        if (!replacementFits(current().draft.text, edit.range, edit.replacement)) return Transition::TextTooLarge;
        if (!editableText(edit.replacement)) return Transition::InvalidText;
        auto draft = current().draft;
        draft.text.replace(edit.range.begin, edit.range.end - edit.range.begin, edit.replacement);
        if (draft == current().draft) return Transition::NoChange;
        if (history_.nextId() == std::numeric_limits<RevisionId>::max()) return Transition::InvalidOutcome;
        auto mapping = correspondence()
            ? std::make_shared<const CorrespondenceMap>(
                  CorrespondenceMap(*correspondence()).edited(history_.nextId(), edit, true, {}, options.realignment))
            : nullptr;
        history_.publish(successor(std::move(draft), std::move(mapping)),
                         options.join ? RevisionHistory::Step::Join : RevisionHistory::Step::Edit);
        return Transition::Applied;
    });
}

std::shared_ptr<const CorrespondenceMap> FileSession::pendingAlignment() const noexcept
{
    const auto &mapping = current().correspondence;
    return mapping && !mapping->aligned() ? mapping : nullptr;
}

Transition FileSession::installAlignment(RevisionId revision, std::shared_ptr<const CorrespondenceMap> aligned)
{
    return withinMemory([&] {
        const auto &now = current();
        if (now.id != revision || !pendingAlignment()) return Transition::StaleRevision;
        if (!aligned || !aligned->aligned() || !now.correspondence->sameAnchors(*aligned))
            return Transition::InvalidAnchor;
        auto draft = now.draft;
        auto scan = resultMarkers(draft.text, markerSize_, aligned.get(), launchFrames_.get());
        draft.unresolvedMarkers = scan.count();
        history_.replaceCurrent(Revision{now.id, now.result, now.decisions, std::move(draft), std::move(aligned),
                                         std::make_shared<const MarkerScan>(std::move(scan))});
        return Transition::Applied;
    });
}

Transition FileSession::validateCommand(const EditingCommand &command, const std::vector<const ResultEdit *> &edits,
                                        bool confirmReplacement) const
{
    const bool wholeFile = command.scope == EditingScope::WholeFile;
    if (wholeFile) {
        if (!command.targets.empty() || edits.size() != 1
            || edits.front()->range != ByteRange{0, current().draft.text.size()})
            return Transition::InvalidAnchor;
        if (!confirmReplacement) return Transition::ConfirmationRequired;
    } else if (command.targets.empty()) {
        return Transition::InvalidAnchor;
    }
    for (const auto &target : command.targets)
        if (const auto refused = validateTarget(target); refused != Transition::Applied) return refused;
    for (std::size_t i = 0; i < edits.size(); ++i) {
        const auto *previous = i ? edits[i - 1] : nullptr;
        if (const auto refused = validateEdit(command, *edits[i], previous, confirmReplacement);
            refused != Transition::Applied)
            return refused;
    }
    if (!validDecisions(command.decisions)) return Transition::InvalidAnchor;
    for (const auto &[id, value] : command.decisions)
        if (!correspondence()->anchor(id)) return Transition::InvalidAnchor;
    return Transition::Applied;
}

Transition FileSession::validateTarget(const ResultAnchor &target) const
{
    if (target.revision != current().id) return Transition::StaleRevision;
    const auto *bound = correspondence()->anchor(target.source.contributionId);
    if (!bound || *bound != target) return Transition::InvalidAnchor;
    if (target.state == AnchorState::Ambiguous) return Transition::AmbiguousTarget;
    if (target.state != AnchorState::Mapped || !target.result) return Transition::InvalidAnchor;
    return Transition::Applied;
}

// Edits come last range first. Two edits can start at one offset only when
// the later one is an insertion there, which then lands before the earlier
// one's replacement. A mapped command replaces only its targets' exact
// ranges, and one with manual work needs confirmation.
Transition FileSession::validateEdit(const EditingCommand &command, const ResultEdit &edit, const ResultEdit *previous,
                                     bool confirmReplacement) const
{
    if (!validByteRange(current().draft.text, edit.range)) return Transition::InvalidAnchor;
    if (!editableText(edit.replacement)) return Transition::InvalidText;
    const auto insertionBefore = [&] {
        return edit.range.begin == edit.range.end && previous->range.begin != previous->range.end;
    };
    if (previous
        && (edit.range.end > previous->range.begin
            || (edit.range.begin == previous->range.begin && !insertionBefore())))
        return Transition::AmbiguousTarget;
    if (command.scope == EditingScope::WholeFile) return Transition::Applied;
    if (!targetOf(command, edit.range)) return Transition::InvalidAnchor;
    const bool manual = std::any_of(command.targets.begin(), command.targets.end(), [&](const auto &anchor) {
        return anchor.result == edit.range && anchor.manualOverlap;
    });
    return manual && !confirmReplacement ? Transition::ConfirmationRequired : Transition::Applied;
}

Transition FileSession::cleanupMarkers(const EditingCommand &command, const std::vector<const ResultEdit *> &edits,
                                       Draft &draft, CorrespondenceMap &updated, MetadataBudget &work) const
{
    const auto markers = planner();
    const auto scan = retainedMarkers(this->markers(), current().draft.text, edits);
    const auto cleanup = markers.edits(draft, updated, command.decisions, markers.sections(draft.text, updated, &scan));
    if (!work.take(cleanup.size(), correspondence()->anchorCount() + draft.text.size()))
        return Transition::TextTooLarge;
    for (const auto &edit : cleanup) {
        updated = edit.rebuilt
            ? std::move(updated).rebuilt(history_.nextId(), edit.range, *edit.rebuilt, Realignment::Deferred)
            : std::move(updated).edited(history_.nextId(), {edit.range, {}}, false, edit.anchor, Realignment::Deferred);
        draft.text = updated.text();
    }
    return Transition::Applied;
}

namespace {
bool editsFit(std::string_view text, const std::vector<const ResultEdit *> &edits)
{
    std::vector<std::string_view> parts;
    parts.reserve(edits.size() * 2 + 1);
    std::size_t from = 0;
    for (const auto *edit : std::views::reverse(edits)) {
        parts.push_back(text.substr(from, edit->range.begin - from));
        parts.push_back(edit->replacement);
        from = edit->range.end;
    }
    parts.push_back(text.substr(from));
    return partsFit(parts);
}
}

Transition FileSession::admitCommandResources(const EditingCommand &command, std::vector<const ResultEdit *> &edits,
                                              MetadataBudget &work) const
{
    if (command.edits.size() > kMaxMetadataEntries || command.targets.size() > kMaxMetadataEntries)
        return Transition::TextTooLarge;
    edits.reserve(command.edits.size());
    for (const auto &edit : command.edits) edits.push_back(&edit);
    // Last range first; at one offset a replacement comes before an insertion.
    std::sort(edits.begin(), edits.end(), [](const auto *a, const auto *b) {
        return a->range.begin != b->range.begin ? a->range.begin > b->range.begin : a->range.end > b->range.end;
    });
    if (!work.take(edits.size(), correspondence()->anchorCount() + current().draft.text.size()))
        return Transition::TextTooLarge;
    MetadataBudget decisions;
    if (!validDecisions(current().draft.decisions, decisions) || !validDecisions(command.decisions, decisions))
        return Transition::InvalidAnchor;
    for (const auto *edit : edits)
        if (!work.take(1, sizeof(*edit) + edit->replacement.size())) return Transition::TextTooLarge;
    for (const auto &target : command.targets)
        if (!work.take(1,
                       sizeof(target) + target.source.contributionId.size() + target.origin.path.size()
                           + target.origin.sessionId.size() + target.origin.sourceObjectId.size()))
            return Transition::TextTooLarge;
    return Transition::Applied;
}

Transition FileSession::applyCommand(const EditingCommand &command, bool confirmReplacement)
{
    return withinMemory([&] {
        if (command.expected != current().id) return Transition::StaleRevision;
        if (support_ != Support::Supported) return Transition::Blocked;
        const auto *mapping = correspondence();
        if (!mapping) return Transition::InvalidAnchor;
        if (!mapping->aligned()) return Transition::Blocked;
        if (history_.nextId() == std::numeric_limits<RevisionId>::max()) return Transition::InvalidOutcome;
        std::vector<const ResultEdit *> edits;
        MetadataBudget work{kMaxAlignmentCells, kMaxAlignmentCells};
        if (const auto refusal = admitCommandResources(command, edits, work); refusal != Transition::Applied)
            return refusal;
        if (const auto refused = validateCommand(command, edits, confirmReplacement); refused != Transition::Applied)
            return refused;
        if (!editsFit(current().draft.text, edits)) return Transition::TextTooLarge;
        const bool wholeFile = command.scope == EditingScope::WholeFile;
        const auto next = history_.nextId();
        auto draft = current().draft;
        for (const auto &[id, value] : command.decisions) draft.decisions[id] = value;
        auto updated = std::make_shared<CorrespondenceMap>(*mapping);
        // `issued` is the edit's range in the command, which names its target.
        const auto apply = [&](const ResultEdit &edit, ByteRange issued) {
            if (!replacementFits(updated->text(), edit.range, edit.replacement)) return false;
            *updated = wholeFile
                ? updated->recomputed(next, edit.replacement, false)
                : std::move(*updated).edited(next, edit, false, targetOf(command, issued)->source.contributionId,
                                             Realignment::Deferred);
            return true;
        };
        for (std::size_t i = 0; i < edits.size(); ++i) {
            const auto *edit = edits[i];
            // An insertion at the start of a replaced range goes in first, so
            // that range's anchor moves past the inserted text instead of
            // following it. The replacement then lies after the insertion.
            if (i + 1 < edits.size() && edits[i + 1]->range.begin == edit->range.begin) {
                const auto *insertion = edits[++i];
                const auto shift = insertion->replacement.size();
                if (!apply(*insertion, insertion->range)
                    || !apply({{edit->range.begin + shift, edit->range.end + shift}, edit->replacement}, edit->range))
                    return Transition::TextTooLarge;
                continue;
            }
            if (!apply(*edit, edit->range)) return Transition::TextTooLarge;
        }
        draft.text = updated->text();
        // Deciding a marker section's last contribution resolves its block in
        // this same history entry, so one undo brings the markers back.
        if (!wholeFile) {
            const auto outcome = cleanupMarkers(command, edits, draft, *updated, work);
            if (outcome != Transition::Applied) return outcome;
        }
        if (!updated->aligned()) *updated = updated->realigned();
        // Choosing the text a hand edit left unchanged still replaces that edit.
        if (draft == current().draft && updated->handEditedAnchors() == mapping->handEditedAnchors()
            && updated->handEditedRanges() == mapping->handEditedRanges())
            return Transition::NoChange;
        history_.publish(
            successor(std::move(draft), std::make_shared<const CorrespondenceMap>(updated->atRevision(next))),
            RevisionHistory::Step::Edit);
        return Transition::Applied;
    });
}

Transition FileSession::undo(RevisionId expected)
{
    return withinMemory([&] {
        if (expected != current().id) return Transition::StaleRevision;
        if (support_ != Support::Supported) return Transition::Blocked;
        if (!canUndo()) return Transition::NoChange;
        if (history_.nextId() == std::numeric_limits<RevisionId>::max()) return Transition::InvalidOutcome;
        history_.publish(restored(history_.previous()), RevisionHistory::Step::Undo);
        return Transition::Applied;
    });
}

Transition FileSession::redo(RevisionId expected)
{
    return withinMemory([&] {
        if (expected != current().id) return Transition::StaleRevision;
        if (support_ != Support::Supported) return Transition::Blocked;
        if (!canRedo()) return Transition::NoChange;
        if (history_.nextId() == std::numeric_limits<RevisionId>::max()) return Transition::InvalidOutcome;
        history_.publish(restored(history_.following()), RevisionHistory::Step::Redo);
        return Transition::Applied;
    });
}

Transition FileSession::discardToCheckpoint(RevisionId expected)
{
    return withinMemory([&] {
        if (expected != current().id) return Transition::StaleRevision;
        if (support_ != Support::Supported) return Transition::Blocked;
        const auto checkpoint = publication_.checkpoint();
        // The history keeps the checkpoint and the launch revision.
        const auto &target = *history_.find(checkpoint ? *checkpoint : history_.launchId());
        // Matching text after undo can still have pending Save callbacks from a
        // discarded revision. Only the checkpoint's own successful transaction is
        // a no-op; otherwise restore its identity and fence those callbacks below.
        if (target.id == current().id && publication_.savedAt(target.id)) return Transition::NoChange;
        if (history_.nextId() == std::numeric_limits<RevisionId>::max()) return Transition::InvalidOutcome;
        history_.publish(restored(target), RevisionHistory::Step::Edit);
        publication_.discardedToCheckpoint(current().id);
        return Transition::Applied;
    });
}

void FileSession::adopt(PublicationState next)
{
    auto held = next.held();
    history_.hold(std::move(held));
    publication_ = std::move(next);
}

Transition FileSession::beginMarkResolved(RevisionId expected, bool confirmUndecided)
{
    return withinMemory([&] {
        if (expected != current().id) return Transition::StaleRevision;
        // Provisional passages can hide a marker line, so review counts
        // markers against the aligned ones.
        if (const auto pending = pendingAlignment())
            if (const auto installed =
                    installAlignment(expected, std::make_shared<const CorrespondenceMap>(pending->realigned()));
                installed != Transition::Applied)
                return installed;
        if (support_ != Support::Supported || current().draft.unresolvedMarkers != 0) return Transition::Blocked;
        if (undecidedCount(current().draft, *mergedDecisions_) != 0 && !confirmUndecided)
            return Transition::ConfirmationRequired;
        auto next = publication_;
        next.markResolved(current().id, confirmUndecided);
        adopt(std::move(next));
        return Transition::Applied;
    });
}

Transition FileSession::recordCheckpoint(RevisionId revision, Outcome outcome, std::string detail)
{
    return withinMemory([&] {
        auto next = publication_;
        const auto recorded = next.recordCheckpoint(history_.find(revision) != nullptr, revision, current().id, outcome,
                                                    std::move(detail));
        if (recorded == Transition::Applied) adopt(std::move(next));
        return recorded;
    });
}

Transition FileSession::recordWrite(RevisionId revision, Outcome outcome, std::string detail)
{
    return withinMemory([&] {
        auto next = publication_;
        const auto recorded = next.recordWrite(revision, current().id, outcome, std::move(detail));
        if (recorded == Transition::Applied) adopt(std::move(next));
        return recorded;
    });
}

Transition FileSession::recordStage(RevisionId revision, Outcome outcome, std::string objectId, std::string mode,
                                    std::string detail)
{
    return withinMemory([&] {
        auto next = publication_;
        const auto recorded =
            next.recordStage(revision, current().id, outcome, std::move(objectId), std::move(mode), std::move(detail));
        if (recorded == Transition::Applied) adopt(std::move(next));
        return recorded;
    });
}

Transition FileSession::discardToStaged(RevisionId expected)
{
    return withinMemory([&] {
        if (expected != current().id) return Transition::StaleRevision;
        const auto &staged = publication_.staged();
        if (support_ != Support::Supported || !staged || !publication_.stagedVerified()) return Transition::Blocked;
        if (current().id == staged->revision) return Transition::NoChange;
        auto next = publication_;
        next.discardedToStaged(history_.nextId());
        auto held = next.held();
        // The history keeps the staged revision.
        history_.reopen(*history_.find(staged->revision));
        history_.hold(std::move(held));
        publication_ = std::move(next);
        return Transition::Applied;
    });
}

Transition FileSession::setSupport(Support support, std::string detail)
{
    return withinMemory([&] {
        if (support == Support::LargeFile) return Transition::InvalidOutcome;
        if (support_ == support && supportDetail_ == detail && !loadFailure_) return Transition::NoChange;
        if (support == Support::Supported && support_ != Support::Supported) {
            // The texts of a file held back were never checked, and a captured
            // one was never aligned, so admitting it repeats what launch does.
            if (loadFailure_ || holdFor(current().draft.text, Support::Supported)) return Transition::Blocked;
            if (snapshots_ && !correspondence()) {
                auto relaunched = relaunchSupported();
                if (!relaunched || relaunched->support != Support::Supported) return Transition::Blocked;
                open(std::move(*relaunched));
            }
        }
        support_ = support;
        supportDetail_ = std::move(detail);
        loadFailure_.reset();
        return Transition::Applied;
    });
}

bool FileSession::launchUntouched() const noexcept
{
    return current().id == history_.launchId() && history_.depth() == 1 && publication_.untouched();
}

std::optional<FileSession::Launch> FileSession::relaunchSupported() const
{
    // Every edit and outcome is blocked while a file is held back, so the
    // launch revision is normally the only one. It never had choices or a
    // correspondence.
    if (!snapshots_ || !launchUntouched()) return std::nullopt;
    const auto revision = history_.nextId();
    if (revision == std::numeric_limits<RevisionId>::max()) return std::nullopt;
    Draft initial{current().draft.text, current().draft.decisions, 0};
    return launch(revision, std::move(initial), Support::Supported, std::nullopt, true);
}

Transition FileSession::loadLargeFile()
{
    return withinMemory([&] {
        if (support_ != Support::LargeFile) return Transition::NoChange;
        auto loaded = relaunchSupported();
        if (!loaded) return Transition::Blocked;
        // An alignment that runs out of memory holds the file back as unreadable instead.
        open(std::move(*loaded));
        return Transition::Applied;
    });
}

FileFacts FileSession::facts() const
{
    const auto checkpoint = publication_.checkpoint();
    return publication_.facts(current(), checkpoint ? history_.find(*checkpoint) : nullptr, support_,
                              undecidedCount(current().draft, *mergedDecisions_));
}
}

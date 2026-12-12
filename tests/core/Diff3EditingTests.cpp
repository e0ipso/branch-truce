#include "core/EditingAssertions.h"
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace {
// Opens the one diff3 block Git wrote for these versions, checks that Git's
// separator is zero-based line `separator`, then keeps each side in turn by
// accepting it and ignoring the other. Mark resolved applies once both are
// decided, and undo, redo and a replay of the drafts give the same text.
void resolvesDiff3Block(const std::string &left, const std::string &earlier, const std::string &right,
                        const std::string &merged, std::size_t separator)
{
    for (const auto kept : {SourceSide::Stage2, SourceSide::Stage3}) {
        const auto other = kept == SourceSide::Stage2 ? SourceSide::Stage3 : SourceSide::Stage2;
        auto file = test_support::diff3File(left, right, earlier, merged);
        const auto launch = file.current().draft;
        const auto scan = file.markers();
        CHECK(scan.orphans.empty() && scan.blocks.size() == 1);
        CHECK(scan.blocks.front().separator.line == separator);
        CHECK(launch.unresolvedMarkers == 1 && file.markerSections().size() == 1);
        CHECK(choose(file, kept, ChoiceAction::Accept) == Transition::Applied);
        const auto partly = file.current().draft;
        // Accepting a deletion removes the other side's text, but the block stays.
        const auto held = file.markers();
        CHECK(partly.unresolvedMarkers == 1 && held.orphans.empty() && file.markerSections().size() == 1);
        CHECK(has(file, Blocker::Undecided) && has(file, Blocker::UnresolvedMarkers));
        CHECK(choose(file, other, ChoiceAction::Ignore) == Transition::Applied);
        const auto chosen = file.current().draft;
        CHECK(chosen.text == (kept == SourceSide::Stage2 ? left : right));
        CHECK(chosen.unresolvedMarkers == 0 && file.markerSections().empty());
        CHECK(!has(file, Blocker::UnresolvedMarkers) && !has(file, Blocker::Undecided));
        CHECK(file.undo(file.current().id) == Transition::Applied);
        CHECK(file.current().draft == partly && file.markers() == held);
        CHECK(file.redo(file.current().id) == Transition::Applied && file.current().draft == chosen);
        CHECK(file.beginMarkResolved(file.current().id) == Transition::Applied);
        auto replayed = test_support::diff3File(left, right, earlier, merged);
        CHECK(test_support::replay(replayed, partly) == Transition::Applied);
        CHECK(replayed.current().draft == partly && replayed.markers() == held);
        CHECK(test_support::replay(replayed, chosen) == Transition::Applied);
        CHECK(replayed.current().draft == chosen && replayed.markers().count() == 0);
        CHECK(replayed.beginMarkResolved(replayed.current().id) == Transition::Applied);
    }
}

void aHeadingUnderlineInTheDiff3BaseIsContent()
{
    auto file = test_support::underlinedBaseFile();
    const auto launch = file.current().draft;
    const auto scan = file.markers();
    CHECK(scan.orphans.empty() && scan.blocks.size() == 1);
    CHECK(engaged(scan.blocks.front().base).line == 5 && scan.blocks.front().separator.line == 9);
    CHECK(launch.unresolvedMarkers == 1 && file.markerSections().size() == 1);
    CHECK(choose(file, SourceSide::Stage2, ChoiceAction::Accept) == Transition::Applied);
    CHECK(file.current().draft.text == launch.text && file.markerSections().size() == 1);
    CHECK(choose(file, SourceSide::Stage3, ChoiceAction::Ignore) == Transition::Applied);
    const auto chosen = file.current().draft;
    CHECK(chosen.text == "intro\nLeft title\n-----------\nleft body\ntail\n");
    CHECK(chosen.unresolvedMarkers == 0 && file.markerSections().empty());
    CHECK(!has(file, Blocker::UnresolvedMarkers) && !has(file, Blocker::Undecided));
    // One undo brings back the whole block with its base text.
    CHECK(file.undo(file.current().id) == Transition::Applied);
    CHECK(file.current().draft.text == launch.text && file.markers() == scan);
    CHECK(file.current().draft.unresolvedMarkers == 1 && file.markerSections().size() == 1);
    CHECK(file.redo(file.current().id) == Transition::Applied && file.current().draft == chosen);
    CHECK(file.beginMarkResolved(file.current().id) == Transition::Applied);
    // Without the earlier version the underline still takes the separator's place.
    auto plain = test_support::underlinedBaseFile(false);
    CHECK(plain.markers() == scanMarkers(launch.text));
    CHECK(plain.markers().blocks.front().separator.line == 7 && plain.markers().orphans.size() == 1);
    CHECK(plain.current().draft.unresolvedMarkers == 2 && plain.markerSections().empty());
}

void aDiff3BlockWithoutMarkerLikeBaseTextIsAssembledAsBefore()
{
    const std::string left = "intro\nleft line\ntail\n";
    const std::string launch =
        "intro\n<<<<<<< ours\nleft line\n||||||| base\nbase line\n=======\nright line\n>>>>>>> theirs\ntail\n";
    auto file = test_support::diff3File(left, "intro\nright line\ntail\n", "intro\nbase line\ntail\n", launch);
    auto plain = test_support::diff3File(left, "intro\nright line\ntail\n", "intro\nbase line\ntail\n", launch, false);
    CHECK(file.markers() == plain.markers() && file.markers() == scanMarkers(launch));
    CHECK(file.markerSections() == plain.markerSections() && file.markerSections().size() == 1);
    CHECK(choose(file, SourceSide::Stage2, ChoiceAction::ResolveUsingSide) == Transition::Applied);
    CHECK(file.current().draft.text == left && file.current().draft.unresolvedMarkers == 0);
    CHECK(file.beginMarkResolved(file.current().id) == Transition::Applied);
}

void aDiff3BaseEndingInAHeadingUnderlineIsClosedByGitsSeparator(bool deleted)
{
    auto file = test_support::underlineEndedBaseFile(true, deleted);
    const auto launch = file.current().draft;
    const auto scan = file.markers();
    CHECK(scan.orphans.empty() && scan.blocks.size() == 1);
    CHECK(engaged(scan.blocks.front().base).line == 4 && scan.blocks.front().separator.line == 7);
    CHECK(launch.unresolvedMarkers == 1 && file.markerSections().size() == 1);
    CHECK(choose(file, SourceSide::Stage2, ChoiceAction::Accept) == Transition::Applied);
    CHECK(file.current().draft.text == launch.text && file.markerSections().size() == 1);
    CHECK(choose(file, SourceSide::Stage3, ChoiceAction::Ignore) == Transition::Applied);
    const auto chosen = file.current().draft;
    CHECK(chosen.text == "intro\nLeft\n-----\ntail\n");
    CHECK(chosen.unresolvedMarkers == 0 && file.markerSections().empty());
    CHECK(!has(file, Blocker::UnresolvedMarkers) && !has(file, Blocker::Undecided));
    CHECK(file.undo(file.current().id) == Transition::Applied);
    CHECK(file.current().draft.text == launch.text && file.markers() == scan);
    CHECK(file.redo(file.current().id) == Transition::Applied && file.current().draft == chosen);
    CHECK(file.beginMarkResolved(file.current().id) == Transition::Applied);
    // Without the earlier version the underline still takes the separator's place.
    auto plain = test_support::underlineEndedBaseFile(false, deleted);
    CHECK(plain.markers() == scanMarkers(launch.text));
    CHECK(plain.markers().blocks.front().separator.line == 6 && plain.markers().orphans.size() == 1);
    CHECK(plain.current().draft.unresolvedMarkers == 2 && plain.markerSections().empty());
}

void gitsSeparatorLiesBetweenABaseEndingAndARightSideStartingWithASeparatorLine()
{
    // The base's underline sits directly above Git's separator and the right
    // side's first line directly below it, three identical lines in a row.
    const std::string left = "intro\nLeft\n-----\ntail\n";
    const std::string earlier = "intro\nTitle\n=======\ntail\n";
    const std::string right = "intro\n=======\nRight\ntail\n";
    const auto merged = test_support::gitDiff3(left, earlier, right);
    CHECK(merged
          == "intro\n<<<<<<< ours\nLeft\n-----\n||||||| base\nTitle\n=======\n=======\n=======\nRight\n"
             ">>>>>>> theirs\ntail\n");
    resolvesDiff3Block(left, earlier, right, merged, 7);
}

void gitsSeparatorLiesBetweenABaseEndingInASeparatorLineAndLeftText()
{
    // The right side starts with a line the left side has too, so both copies
    // of it are equally good matches for the right side's line, and the left
    // side's deletion lies between two lines its region shares with the right.
    const std::string left = "intro\nLeft\n-----\ntail\n";
    const std::string earlier = "intro\nTitle\n=======\ntail\n";
    const std::string right = "intro\nLeft\nRight\n-----\ntail\n";
    const auto merged = test_support::gitDiff3(left, earlier, right);
    CHECK(merged
          == "intro\n<<<<<<< ours\nLeft\n-----\n||||||| base\nTitle\n=======\n=======\nLeft\nRight\n-----\n"
             ">>>>>>> theirs\ntail\n");
    resolvesDiff3Block(left, earlier, right, merged, 7);
}

// Versions whose conflict reaches the end of the file after the lines in
// `common`, and the result Git writes for them.
struct EndOfFileConflict {
    const char *title;
    std::string common;
    std::string left;
    std::string earlier;
    std::string right;
    std::string merged;
    std::size_t separator;
};

// One side's conflicting text, then the other's, each line ending kept.
std::string combined(const std::string &first, const std::string &second)
{
    const bool ended = first.empty() || second.empty() || first.back() == '\n';
    return first + (ended ? "" : "\n") + second;
}

// Git ends a side's last line before it writes the next marker line, so a
// block at the end of sides without a final newline holds line endings the
// sides lack. The block is still one conflict, and each choice writes the
// chosen text with the chosen side's final newline or without it.
void aDiff3BlockAtTheEndOfAFileWithoutAFinalNewlineResolves(const EndOfFileConflict &conflict)
{
    const auto &[title, common, left, earlier, right, expected, separator] = conflict;
    (void)title;
    const auto merged = test_support::gitDiff3(left, earlier, right);
    CHECK(merged == expected);
    resolvesDiff3Block(left, earlier, right, merged, separator);
    const auto ours = left.substr(common.size());
    const auto theirs = right.substr(common.size());
    const std::tuple<SourceSide, ChoiceAction, std::string> choices[] = {
        {SourceSide::Stage2, ChoiceAction::ResolveUsingSide, left},
        {SourceSide::Stage3, ChoiceAction::ResolveUsingSide, right},
        {SourceSide::Stage2, ChoiceAction::CombineLeftFirst, common + combined(ours, theirs)},
        {SourceSide::Stage2, ChoiceAction::CombineRightFirst, common + combined(theirs, ours)},
    };
    for (const auto &[side, action, chosen] : choices) {
        auto file = test_support::diff3File(left, right, earlier, merged);
        CHECK(file.conflictCount() == 1 && file.conflicts().regions.size() == 1);
        CHECK(file.markers().orphans.empty() && file.markerSections().size() == 1);
        CHECK(choose(file, side, action) == Transition::Applied);
        CHECK(file.current().draft.text == chosen);
        CHECK(file.current().draft.unresolvedMarkers == 0 && file.conflictCount() == 0);
        CHECK(file.beginMarkResolved(file.current().id) == Transition::Applied);
    }
}

// Git wrote two sections into one block around a line both sides share, at
// the end of sides without a final newline. Whether the cleanup deletes text
// or rebuilds the block in section order, no two kept lines join.
void aSplitBlockAtTheEndOfAFileWithoutAFinalNewlineKeepsItsLines()
{
    const std::string left = "a\nX\nm\nY";
    const std::string earlier = "a\nB\nC\nD";
    const std::string right = "a\nP\nm\nQ";
    const auto merged = test_support::gitDiff3(left, earlier, right);
    CHECK(merged == "a\n<<<<<<< ours\nX\nm\nY\n||||||| base\nB\nC\nD\n=======\nP\nm\nQ\n>>>>>>> theirs\n");
    const std::pair<ChoiceAction, std::string> lastSection[] = {
        {ChoiceAction::ResolveUsingSide, "a\nP\nm\nY"},
        {ChoiceAction::CombineRightFirst, "a\nP\nm\nQ\nY"},
    };
    for (const auto &[action, chosen] : lastSection) {
        auto file = test_support::diff3File(left, right, earlier, merged);
        const auto sections = file.markerSections();
        CHECK(file.conflictCount() == 1 && sections.size() == 1 && sections.front().sections.size() == 2);
        CHECK(choose(file, SourceSide::Stage3, ChoiceAction::ResolveUsingSide, ChoiceScope::Section, 0)
              == Transition::Applied);
        CHECK(choose(file, SourceSide::Stage2, action, ChoiceScope::Section, 1) == Transition::Applied);
        CHECK(file.current().draft.text == chosen);
        CHECK(file.current().draft.unresolvedMarkers == 0 && file.conflictCount() == 0);
    }
}

// Versions whose one conflict block Git writes beside lines it merged
// cleanly, and the result text before, inside and after that block.
struct BesideCleanMerge {
    const char *title;
    std::string_view earlier;
    std::string_view left;
    std::string_view right;
    std::string_view before;
    std::string_view ours;
    std::string_view theirs;
    std::string_view after;
};

// The lines Git merged cleanly lie outside the one block it writes. The app's
// own comparison of the two sides gives sections that reach past the block,
// and none of them fills it. The block gets a section made from its own two
// regions instead. It is one conflict whose two scopes map, and all of its
// decisions count as undecided, an empty scope's decision too. The candidate
// sections it replaces leave the choices, and their anchors are unbound. Each
// choice writes the chosen text in one step that undo and a replay repeat.
void aBlockBesideACleanMergeIsOneConflictWithWorkingChoices(const BesideCleanMerge &conflict,
                                                            test_support::ConflictStyle style)
{
    const std::string earlier(conflict.earlier);
    const std::string left(conflict.left);
    const std::string right(conflict.right);
    const std::string before(conflict.before);
    const std::string ours(conflict.ours);
    const std::string theirs(conflict.theirs);
    const std::string after(conflict.after);
    const std::tuple<SourceSide, ChoiceAction, std::string> choices[] = {
        {SourceSide::Stage2, ChoiceAction::ResolveUsingSide, before + ours + after},
        {SourceSide::Stage3, ChoiceAction::ResolveUsingSide, before + theirs + after},
        {SourceSide::Stage2, ChoiceAction::CombineLeftFirst, before + ours + theirs + after},
        {SourceSide::Stage2, ChoiceAction::CombineRightFirst, before + theirs + ours + after},
    };
    for (const auto &[side, action, chosen] : choices) {
        SCOPE(name(action));
        auto file = test_support::diff3File(left, right, earlier, style);
        const auto launch = file.current().draft;
        CHECK_EQ(file.conflictCount(), std::size_t{1});
        CHECK(file.facts().undecided == launch.decisions.size() && !launch.decisions.empty());
        const auto sections = file.markerSections();
        CHECK(sections.size() == 1 && sections.front().sections.size() == 1);
        const auto &section = sections.front().sections.front();
        for (const auto scopeSide : {SourceSide::Stage2, SourceSide::Stage3}) {
            const auto *scope = file.catalogue().section(section, scopeSide);
            CHECK(scope != nullptr && anchor(file, scope->source.contributionId).state == AnchorState::Mapped);
        }
        const auto candidates = choiceTargets(sourcesOf(file), *file.algorithm());
        CHECK(!candidates.empty());
        for (const auto &candidate : candidates) {
            // A line pick with the same range as one of the block section's
            // has the same ID, and its anchor serves that section now.
            const auto *kept = file.catalogue().find(candidate.source.contributionId);
            CHECK(kept ? kept->section == section
                       : file.correspondence()->anchor(candidate.source.contributionId) == nullptr);
        }
        const auto &target = *file.catalogue().section(section, side);
        const auto preview = previewChoice(file, file.current().id, target.source.contributionId, action);
        CHECK(applyChoice(file, preview, true) == Transition::Applied);
        const auto resolved = file.current().draft;
        CHECK_EQ(resolved.text, chosen);
        CHECK(resolved.unresolvedMarkers == 0 && file.conflictCount() == 0);
        CHECK(file.undo(file.current().id) == Transition::Applied);
        CHECK(file.current().draft == launch && file.conflictCount() == 1);
        CHECK(file.redo(file.current().id) == Transition::Applied && file.current().draft == resolved);
        auto replayed = test_support::diff3File(left, right, earlier, style);
        CHECK(test_support::replay(replayed, resolved) == Transition::Applied);
        CHECK(replayed.current().draft == resolved && replayed.conflictCount() == 0);
    }
}

const BesideCleanMerge kBesideCleanMerges[] = {
    {"the right side repeats the title", "title\n\nintro\n\nnext\n", "title\n\nintro edited\n\nnext\n",
     "title\ntitle\n\nadded\nintro\nnext\n", "title\ntitle\n\n", "intro edited\n\n", "added\nintro\n", "next\n"},
    {"the left side deletes a paragraph between blank lines", "T\n\nfirst\n\nsecond\n", "T\n\n\nsecond\n",
     "T\n\n\nfirst\n\nsecond\n", "T\n\n", "", "\nfirst\n", "\nsecond\n"},
};

// A stray separator line after the block is an orphan marker line, text that
// neither side has. The block's regions still have a unique source range, so
// the block keeps its own section and the file counts the block and the
// orphan line. Use left resolves the block and keeps the stray line.
void aStrayMarkerLineLeavesTheBlockBesideACleanMergeTied(test_support::ConflictStyle style)
{
    const auto &conflict = kBesideCleanMerges[0];
    const std::string earlier(conflict.earlier);
    const std::string left(conflict.left);
    const std::string right(conflict.right);
    const std::string stray = "=======\n";
    const auto merged = test_support::gitDiff3(left, earlier, right, style) + stray;
    auto file = test_support::diff3File(left, right, earlier, merged);
    const auto scan = file.markers();
    CHECK(scan.blocks.size() == 1 && scan.orphans.size() == 1);
    const auto sections = file.markerSections();
    CHECK(sections.size() == 1 && sections.front().sections.size() == 1);
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3}) {
        const auto *scope = file.catalogue().section(sections.front().sections.front(), side);
        CHECK(scope != nullptr && anchor(file, scope->source.contributionId).state == AnchorState::Mapped);
    }
    CHECK_EQ(file.conflictCount(), std::size_t{2});
    CHECK(choose(file, SourceSide::Stage2, ChoiceAction::ResolveUsingSide) == Transition::Applied);
    CHECK_EQ(file.current().draft.text,
             std::string(conflict.before) + std::string(conflict.ours) + std::string(conflict.after) + stray);
    CHECK(file.markers().blocks.empty() && file.markers().orphans.size() == 1);
    CHECK_EQ(file.conflictCount(), std::size_t{1});
}

// Both sides add the same blank line above the line they change. In diff3
// style Git copies that line into both regions, so the section from the
// app's own comparison of the sides follows shared text in each region and
// ties the block without filling it. A combination writes both texts into the
// ours region and leaves the theirs scope empty at the edge of its region.
// The marker cleanup keeps the tie that the choice was planned with, so it
// removes the block in the same step, from either scope and in either order.
void bothOrdersResolveABlockWhoseRegionsShareALine(test_support::ConflictStyle style)
{
    const std::string earlier = "old\n";
    const std::string left = "\nold\n";
    const std::string right = "\nnew\n";
    const std::pair<ChoiceAction, std::string> combinations[] = {
        {ChoiceAction::CombineLeftFirst, "\nold\nnew\n"},
        {ChoiceAction::CombineRightFirst, "\nnew\nold\n"},
    };
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3}) {
        for (const auto &[action, chosen] : combinations) {
            SCOPE(std::string(name(action)) + " from the " + name(side));
            auto file = test_support::diff3File(left, right, earlier, style);
            const auto launch = file.current().draft;
            CHECK_EQ(file.conflictCount(), std::size_t{1});
            const auto sections = file.markerSections();
            CHECK(sections.size() == 1 && sections.front().sections.size() == 1);
            const auto &target = *file.catalogue().section(sections.front().sections.front(), side);
            const auto preview = previewChoice(file, file.current().id, target.source.contributionId, action);
            CHECK(preview.state == Transition::ConfirmationRequired && preview.markers == MarkerEffect::Removed);
            CHECK(applyChoice(file, preview, true) == Transition::Applied);
            const auto resolved = file.current().draft;
            CHECK_EQ(resolved.text, chosen);
            CHECK(resolved.unresolvedMarkers == 0 && file.conflictCount() == 0);
            CHECK(file.undo(file.current().id) == Transition::Applied);
            CHECK(file.current().draft == launch && file.conflictCount() == 1);
            CHECK(file.redo(file.current().id) == Transition::Applied && file.current().draft == resolved);
            auto replayed = test_support::diff3File(left, right, earlier, style);
            CHECK(test_support::replay(replayed, resolved) == Transition::Applied);
            CHECK(replayed.current().draft == resolved && replayed.conflictCount() == 0);
        }
    }
}

const EndOfFileConflict kEndOfFileConflicts[] = {
    {"neither side ends with a newline", "one\n", "one\ntwo", "one\ntwo\nthree", "one\ntwo\nTHREE",
     "one\n<<<<<<< ours\ntwo\n||||||| base\ntwo\nthree\n=======\ntwo\nTHREE\n>>>>>>> theirs\n", 6},
    {"one changed line on each side", "one\nkeep\n", "one\nkeep\nLEFT", "one\nkeep\nBASE", "one\nkeep\nRIGHT",
     "one\nkeep\n<<<<<<< ours\nLEFT\n||||||| base\nBASE\n=======\nRIGHT\n>>>>>>> theirs\n", 6},
    {"only the left side ends without a newline", "one\n", "one\ntwo", "one\ntwo\nthree\n", "one\ntwo\nTHREE\n",
     "one\n<<<<<<< ours\ntwo\n||||||| base\ntwo\nthree\n=======\ntwo\nTHREE\n>>>>>>> theirs\n", 6},
    {"only the right side ends without a newline", "one\nkeep\n", "one\nkeep\nLEFT\n", "one\nkeep\nBASE",
     "one\nkeep\nRIGHT", "one\nkeep\n<<<<<<< ours\nLEFT\n||||||| base\nBASE\n=======\nRIGHT\n>>>>>>> theirs\n", 6},
    {"the left side deletes the last line", "one\ntwo\n", "one\ntwo\n", "one\ntwo\nthree", "one\ntwo\nTHREE",
     "one\ntwo\n<<<<<<< ours\n||||||| base\nthree\n=======\nTHREE\n>>>>>>> theirs\n", 5},
};
}

int main()
{
    test_support::Suite suite("Diff3EditingTests");
    suite.run("a heading underline in the diff3 base is content and the block resolves",
              aHeadingUnderlineInTheDiff3BaseIsContent);
    suite.run("a diff3 block without marker-like base text is assembled as before",
              aDiff3BlockWithoutMarkerLikeBaseTextIsAssembledAsBefore);
    for (const bool deleted : {false, true})
        suite.run(titled("a diff3 base ending in a heading underline is closed by Git's separator",
                         {deleted ? "right side deletes the hunk" : "right side changes the hunk"}),
                  [=] { aDiff3BaseEndingInAHeadingUnderlineIsClosedByGitsSeparator(deleted); });
    suite.run("Git's separator lies between a base ending and a right side starting with a separator line",
              gitsSeparatorLiesBetweenABaseEndingAndARightSideStartingWithASeparatorLine);
    suite.run("Git's separator lies between a base ending in a separator line and left text",
              gitsSeparatorLiesBetweenABaseEndingInASeparatorLineAndLeftText);
    for (const auto &conflict : kEndOfFileConflicts)
        suite.run(titled("a diff3 block at the end of a file without a final newline resolves", {conflict.title}),
                  [&] { aDiff3BlockAtTheEndOfAFileWithoutAFinalNewlineResolves(conflict); });
    suite.run("a split diff3 block at the end of a file without a final newline keeps its lines",
              aSplitBlockAtTheEndOfAFileWithoutAFinalNewlineKeepsItsLines);
    using test_support::ConflictStyle;
    const std::pair<ConflictStyle, const char *> styles[] = {
        {ConflictStyle::Merge, "merge"}, {ConflictStyle::Diff3, "diff3"}, {ConflictStyle::Zdiff3, "zdiff3"}};
    for (const auto &conflict : kBesideCleanMerges)
        for (const auto &[style, label] : styles)
            suite.run(
                titled("a block beside a clean merge is one conflict with working choices", {conflict.title, label}),
                [&conflict, style] { aBlockBesideACleanMergeIsOneConflictWithWorkingChoices(conflict, style); });
    for (const auto &[style, label] : styles) {
        suite.run(titled("a stray marker line leaves the block beside a clean merge tied", {label}),
                  [style] { aStrayMarkerLineLeavesTheBlockBesideACleanMergeTied(style); });
        suite.run(titled("both orders resolve a block whose regions share a line", {label}),
                  [style] { bothOrdersResolveABlockWhoseRegionsShareALine(style); });
    }
    return suite.report();
}

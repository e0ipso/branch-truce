// A sweep over conflicts that `git merge-file` writes for generated edits of
// a code-like and a prose-like text, in each conflict style.
#include "core/EditingAssertions.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {
using test_support::ConflictStyle;

constexpr std::string_view kCode = "#include <vector>\n"
                                   "\n"
                                   "int sum(const std::vector<int> &values)\n"
                                   "{\n"
                                   "    int total = 0;\n"
                                   "    for (int value : values)\n"
                                   "        total += value;\n"
                                   "    return total;\n"
                                   "}\n"
                                   "\n"
                                   "int main()\n"
                                   "{\n"
                                   "    std::vector<int> values{1, 2, 3};\n"
                                   "    if (values.empty())\n"
                                   "        return 1;\n"
                                   "    return sum(values) == 6 ? 0 : 1;\n"
                                   "}\n";

constexpr std::string_view kProse = "Title\n"
                                    "\n"
                                    "Branch Truce resolves Git conflicts.\n"
                                    "\n"
                                    "It shows both sides and the result.\n"
                                    "\n"
                                    "Choose a side, or keep both.\n"
                                    "\n"
                                    "Notes\n"
                                    "\n"
                                    "The end.\n";

// The seed of every generated edit, so a failure repeats on each run.
constexpr std::uint32_t kSeed = 20261211;
// The base, left and right versions made from each input.
constexpr int kVersionsPerInput = 96;

using Lines = std::vector<std::string>;

// A number from 0 to `count` - 1. It uses the engine's output directly,
// because the standard distributions give different numbers in different
// standard libraries.
std::size_t pick(std::mt19937 &random, std::size_t count) { return random() % count; }

Lines splitLines(std::string_view text)
{
    Lines lines;
    for (std::size_t begin = 0; begin < text.size();) {
        const auto end = text.find('\n', begin);
        lines.emplace_back(text.substr(begin, end - begin + 1));
        begin = end + 1;
    }
    return lines;
}

std::string joined(const Lines &lines)
{
    std::string text;
    for (const auto &line : lines) text += line;
    return text;
}

// Applies one or two line edits near line `centre`: insert a new or blank
// line, delete a line, change a line, or copy a neighbouring line. `tag` makes
// the new text of each side differ.
std::string edited(Lines lines, std::size_t centre, std::mt19937 &random, std::string_view tag)
{
    const auto edits = 1 + pick(random, 2);
    for (std::size_t count = 0; count < edits; ++count) {
        // A line from two above `centre` to two below it.
        const auto near = centre + pick(random, 5);
        const auto at = std::min(near > 2 ? near - 2 : 0, lines.size() - 1);
        const auto fresh = std::string(tag) + " line " + std::to_string(count) + "\n";
        switch (pick(random, 5)) {
        case 0: lines.insert(lines.begin() + static_cast<long>(at), fresh); break;
        case 1: lines.insert(lines.begin() + static_cast<long>(at), "\n"); break;
        case 2:
            if (lines.size() > 1) lines.erase(lines.begin() + static_cast<long>(at));
            break;
        case 3: lines[at] = std::string(tag) + " " + lines[at]; break;
        default: {
            const auto from = at + 1 < lines.size() ? at + 1 : at - (at > 0 ? 1 : 0);
            const auto copied = lines[from];
            lines.insert(lines.begin() + static_cast<long>(at), copied);
        }
        }
    }
    return joined(lines);
}

struct Versions {
    std::string earlier;
    std::string left;
    std::string right;
};

// Versions in which both sides edit lines near one place of `input`.
std::vector<Versions> generated(std::string_view input, std::mt19937 &random)
{
    const auto lines = splitLines(input);
    std::vector<Versions> result;
    for (int index = 0; index < kVersionsPerInput; ++index) {
        const auto centre = pick(random, lines.size());
        auto left = edited(lines, centre, random, "ours");
        auto right = edited(lines, centre, random, "theirs");
        result.push_back({std::string(input), std::move(left), std::move(right)});
    }
    return result;
}

const char *name(ConflictStyle style)
{
    switch (style) {
    case ConflictStyle::Merge: return "merge";
    case ConflictStyle::Diff3: return "diff3";
    case ConflictStyle::Zdiff3: break;
    }
    return "zdiff3";
}

struct Counts {
    std::size_t merges = 0;
    std::size_t conflicted = 0;
    std::size_t blocks = 0;
    std::size_t tied = 0;
    std::size_t unlocated = 0;
    std::size_t emptyRegions = 0;
    std::size_t applied = 0;
    std::size_t edits = 0;
    std::size_t editsAtBlockEnd = 0;
};

std::string sourceText(const FileSession &file, SourceSide side, ByteRange range)
{
    return capturedSide(file, side).worktree.utf8.substr(range.begin, range.end - range.begin);
}

// The result text between a block's marker lines that holds `side`'s text.
ByteRange sideRegion(const MarkerRange &block, SourceSide side)
{
    if (side == SourceSide::Stage3) return {block.separator.bytes.end, block.end.bytes.begin};
    return {block.begin.bytes.end, block.base ? block.base->bytes.begin : block.separator.bytes.begin};
}

// Edit on a section scope through the scoped choice path. It places the
// cursor on the scope's result text, in the block's region of that side. A
// deletion scope has no text, and its place can be the end of the block,
// after the end marker line. Edit changes neither the draft nor the history.
void checkEdit(const FileSession &file, const MarkerRange &block, const ChoiceTarget &scope, Counts &counts)
{
    SCOPE(std::string("edit from the ") + name(scope.source.side));
    auto copy = file;
    const auto preview = previewChoice(copy, copy.current().id, scope.source.contributionId, ChoiceAction::Edit);
    CHECK(preview.state == Transition::Applied && preview.note == ChoiceNote::Edit);
    const auto located = test_support::engaged(preview.affectedRange);
    CHECK(located == test_support::engaged(anchor(file, scope.source.contributionId).result));
    const ByteRange end{block.end.bytes.end, block.end.bytes.end};
    const bool deletion = scope.source.range.begin == scope.source.range.end;
    CHECK(contains(sideRegion(block, scope.source.side), located) || (deletion && located == end));
    if (located == end) ++counts.editsAtBlockEnd;
    CHECK(applyChoice(copy, preview) == Transition::NoChange);
    CHECK(copy.current().id == file.current().id && copy.current().draft == file.current().draft);
    ++counts.edits;
}

// Previews Use left, Use right and Both in both orders on a section of a
// launch block. Each must succeed. A block that holds only this section
// loses its markers when a copy of the session applies the choice, and, when
// the section's scopes are the block's two regions, the result holds the
// chosen region text in place of the block. Edit works on both scopes.
void checkChoices(const FileSession &file, const MarkerRange &block, const std::string &section, bool alone,
                  Counts &counts)
{
    const auto *left = file.catalogue().section(section, SourceSide::Stage2);
    const auto *right = file.catalogue().section(section, SourceSide::Stage3);
    CHECK(left != nullptr && right != nullptr);
    for (const auto *scope : {left, right}) {
        CHECK(anchor(file, scope->source.contributionId).state == AnchorState::Mapped);
        checkEdit(file, block, *scope, counts);
    }
    const auto ours = sourceText(file, SourceSide::Stage2, left->source.range);
    const auto theirs = sourceText(file, SourceSide::Stage3, right->source.range);
    const auto &launch = file.current().draft.text;
    const bool filled = ours == slice(launch, sideRegion(block, SourceSide::Stage2))
        && theirs == slice(launch, sideRegion(block, SourceSide::Stage3));
    const std::tuple<const ChoiceTarget *, ChoiceAction, std::string> choices[] = {
        {left, ChoiceAction::ResolveUsingSide, ours},
        {right, ChoiceAction::ResolveUsingSide, theirs},
        {left, ChoiceAction::CombineLeftFirst, ours + theirs},
        {left, ChoiceAction::CombineRightFirst, theirs + ours},
    };
    for (const auto &[target, action, chosen] : choices) {
        SCOPE(std::string(name(action)) + " from the " + name(target->source.side));
        auto copy = file;
        const auto preview = previewChoice(copy, copy.current().id, target->source.contributionId, action);
        // Every combination asks for confirmation before it applies.
        const bool combined = action != ChoiceAction::ResolveUsingSide;
        CHECK_EQ(preview.state, combined ? Transition::ConfirmationRequired : Transition::Applied);
        if (!alone) continue;
        CHECK(preview.markers == MarkerEffect::Removed);
        CHECK(applyChoice(copy, preview, true) == Transition::Applied);
        ++counts.applied;
        CHECK_EQ(copy.markers().blocks.size(), file.markers().blocks.size() - 1);
        CHECK_EQ(copy.markers().orphans.size(), file.markers().orphans.size());
        if (filled)
            CHECK_EQ(copy.current().draft.text,
                     launch.substr(0, block.begin.bytes.begin) + chosen + launch.substr(block.end.bytes.end));
    }
}

// Every launch block whose two regions have a unique source range is tied to
// a section, and each of its sections offers working choices.
void checkMerge(const Versions &versions, ConflictStyle style, Counts &counts)
{
    ++counts.merges;
    const auto merged = test_support::gitDiff3(versions.left, versions.earlier, versions.right, style);
    if (merged.find("<<<<<<< ours\n") == std::string::npos) return;
    ++counts.conflicted;
    const auto file = test_support::diff3File(versions.left, versions.right, versions.earlier, merged);
    const auto &scan = file.markers();
    CHECK(file.correspondence() != nullptr);
    const auto ours = launchRegionSources(*file.correspondence(), scan, SourceSide::Stage2);
    const auto theirs = launchRegionSources(*file.correspondence(), scan, SourceSide::Stage3);
    const auto sections = file.markerSections();
    for (std::size_t index = 0; index < scan.blocks.size(); ++index) {
        SCOPE("block " + std::to_string(index) + " of " + test_support::quoted(merged));
        ++counts.blocks;
        const std::optional<ByteRange> left = ours[index];
        const std::optional<ByteRange> right = theirs[index];
        if (!left || !right) {
            ++counts.unlocated;
            continue;
        }
        // Launch derives no section for a block whose two regions are empty.
        if (left->begin == left->end && right->begin == right->end) {
            ++counts.emptyRegions;
            continue;
        }
        const auto &block = scan.blocks[index];
        const auto held = std::find_if(sections.begin(), sections.end(),
                                       [&](const MarkerSection &section) { return section.block == block; });
        CHECK(held != sections.end() && !held->sections.empty());
        ++counts.tied;
        for (const auto &section : held->sections) {
            SCOPE("section " + section);
            checkChoices(file, block, section, held->sections.size() == 1, counts);
        }
    }
}

void everyLocatedBlockOffersWorkingChoices()
{
    const auto started = std::chrono::steady_clock::now();
    // A fixed seed makes every failing merge reproducible.
    std::mt19937 random(kSeed); // NOLINT(bugprone-random-generator-seed)
    Counts counts;
    for (const auto &[label, input] : {std::pair{"code", kCode}, std::pair{"prose", kProse}}) {
        const auto versions = generated(input, random);
        for (std::size_t index = 0; index < versions.size(); ++index) {
            const auto &version = versions[index];
            SCOPE(std::string(label) + " versions " + std::to_string(index) + ": earlier "
                  + test_support::quoted(version.earlier) + ", left " + test_support::quoted(version.left) + ", right "
                  + test_support::quoted(version.right));
            for (const auto style : {ConflictStyle::Merge, ConflictStyle::Diff3, ConflictStyle::Zdiff3}) {
                SCOPE(std::string("style ") + name(style));
                checkMerge(version, style, counts);
            }
        }
    }
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started);
    std::cout << "seed " << kSeed << ": " << counts.merges << " merges, " << counts.conflicted << " conflicted, "
              << counts.blocks << " blocks, " << counts.tied << " tied, " << counts.unlocated
              << " without a unique source range, " << counts.emptyRegions << " with two empty regions, "
              << counts.applied << " choices applied, " << counts.edits << " edits located, " << counts.editsAtBlockEnd
              << " of them deletions at the block's end, " << elapsed.count() << " ms\n";
    // Too few conflicts would leave the sweep proving little.
    CHECK_GE(counts.tied, std::size_t{100});
}
}

int main()
{
    test_support::Suite suite("ConflictSweepTests");
    suite.run("every located launch block offers working choices", everyLocatedBlockOffersWorkingChoices);
    return suite.report();
}

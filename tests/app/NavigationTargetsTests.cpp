#include "TestHarness.h"
#include "app/NavigationTargets.h"
#include "core/SessionFixtures.h"
#include "fixtures/ChoiceFile.h"
#include <algorithm>
#include <string_view>

using namespace branch_truce;

namespace {
bool at(const ScopeTarget &target, std::size_t begin, std::size_t end, SourceSide side)
{
    return target.byteBegin == begin && target.byteEnd == end && target.resultRange && target.side == side;
}

const std::string &lineChoice(const FileSession &file, SourceSide side, std::size_t occurrence = 0)
{
    return test_support::choiceTarget(file, side, ChoiceScope::Line, occurrence).source.contributionId;
}

// Both sides change the first and the last line; the result is the left side.
FileSession edgeFile()
{
    return test_support::choiceFile("left start\nmiddle\nleft end\n", "right start\nmiddle\nright end\n");
}

// Deletes the line `line` at its `occurrence`-th place in the result, or
// inserts it at the end when `occurrence` is npos.
void typeOrDelete(FileSession &file, std::string_view line, std::size_t occurrence)
{
    const auto &text = file.current().draft.text;
    if (occurrence == std::string::npos) {
        CHECK(file.editResult(file.current().id, {{text.size(), text.size()}, std::string(line)})
              == Transition::Applied);
        return;
    }
    auto at = text.find(line);
    for (; occurrence > 0 && at != std::string::npos; --occurrence) at = text.find(line, at + 1);
    CHECK(at != std::string::npos);
    CHECK(file.editResult(file.current().id, {{at, at + line.size()}, ""}) == Transition::Applied);
}

// The count the stepper and file row show equals `count`, and the stepper has
// `stops` stops in byte order.
void expectConflicts(const FileSession &file, std::size_t count, std::size_t stops)
{
    CHECK(file.conflictCount() == count);
    const auto targets = conflictTargets(file);
    CHECK(targets.size() == stops);
    const auto resultStops = std::count_if(targets.begin(), targets.end(), [](const auto &t) { return t.resultRange; });
    CHECK(static_cast<std::size_t>(resultStops) == file.conflictRegions().size());
}
}

int main()
{
    test_support::Suite suite("navigation-targets");

    // the target builders are pure functions of the file.
    suite.run("a file without a correspondence or without differences has no targets", [] {
        const FileSession plain("plain", "plain.txt", {"text\n", {}, 0});
        CHECK(!plain.correspondence());
        CHECK(differenceTargets(plain).empty());
        CHECK(undecidedTargets(plain).empty());
        const auto same = test_support::choiceFile("same\n", "same\n");
        CHECK(same.correspondence() && same.choices().empty());
        CHECK(differenceTargets(same).empty());
        CHECK(undecidedTargets(same).empty());
    });

    suite.run("differences at the start and end of the result are one target each, in result order", [] {
        const auto file = edgeFile();
        const auto &result = file.current().draft.text;
        const auto targets = differenceTargets(file);
        CHECK(targets.size() == 2);
        CHECK(at(targets.front(), 0, 11, SourceSide::Stage3));
        CHECK(at(targets.back(), 18, result.size(), SourceSide::Stage3));
        CHECK(targets.front().contributionId.empty() && targets.back().contributionId.empty());
    });

    suite.run("undecided lines at the start and end of the result stand in for their sections", [] {
        const auto file = edgeFile();
        const auto &result = file.current().draft.text;
        const auto targets = undecidedTargets(file);
        // Each side has one line choice per region, so no section is a target.
        CHECK(targets.size() == 4);
        CHECK(at(targets[0], 0, 11, SourceSide::Stage2)
              && targets[0].contributionId == lineChoice(file, SourceSide::Stage2));
        CHECK(at(targets[1], 0, 11, SourceSide::Stage3)
              && targets[1].contributionId == lineChoice(file, SourceSide::Stage3));
        CHECK(at(targets[2], 18, result.size(), SourceSide::Stage2)
              && targets[2].contributionId == lineChoice(file, SourceSide::Stage2, 1));
        CHECK(at(targets[3], 18, result.size(), SourceSide::Stage3)
              && targets[3].contributionId == lineChoice(file, SourceSide::Stage3, 1));
        for (const auto &target : file.choices()) {
            CHECK(undecidedChoice(file, target));
            CHECK(sectionHasLine(file, target));
        }
    });

    suite.run("an undecided choice next to a decided one stays a target and the decided one does not", [] {
        auto file = test_support::markedFile();
        const auto before = undecidedTargets(file);
        CHECK(before.size() == 6);
        const auto &left = test_support::choiceTarget(file, SourceSide::Stage2, ChoiceScope::Section);
        CHECK(applyChoice(
                  file, previewChoice(file, file.current().id, left.source.contributionId, ChoiceAction::Accept), true)
              == Transition::Applied);
        const auto after = undecidedTargets(file);
        CHECK(after.size() == 4);
        for (std::size_t occurrence = 0; occurrence < 2; ++occurrence) {
            const auto &decided = test_support::choiceTarget(file, SourceSide::Stage2, ChoiceScope::Line, occurrence);
            CHECK(!undecidedChoice(file, decided));
            CHECK(std::none_of(after.begin(), after.end(), [&](const auto &target) {
                return target.contributionId == decided.source.contributionId;
            }));
        }
        // The right side of the same region is still open, ahead of the later region.
        CHECK(after[0].contributionId == lineChoice(file, SourceSide::Stage3));
        CHECK(after[1].contributionId == lineChoice(file, SourceSide::Stage3, 1));
        CHECK(after[0].side == SourceSide::Stage3 && after[1].side == SourceSide::Stage3);
        CHECK(undecidedChoice(file, test_support::choiceTarget(file, SourceSide::Stage3, ChoiceScope::Line)));
        CHECK(after[0].byteBegin == before[2].byteBegin && after[0].byteEnd == before[2].byteEnd);
        CHECK(std::is_sorted(after.begin(), after.end(),
                             [](const auto &l, const auto &r) { return l.byteBegin < r.byteBegin; }));
    });

    suite.run("a conflict whose result text cannot be mapped is a stop at its source text", [] {
        auto file = test_support::markedFile();
        expectConflicts(file, 2, 2);
        // The whole result is replaced with text neither side has, so no
        // anchor of either conflict stays mapped.
        auto draft = file.current().draft;
        draft.text = "nothing either side wrote\n";
        CHECK(file.replaceDraft(file.current().id, draft) == Transition::Applied);
        CHECK(file.conflictRegions().empty() && file.conflicts().unmapped.size() == 2);
        expectConflicts(file, 2, 2);
        const auto targets = conflictTargets(file);
        for (const auto &target : targets) {
            CHECK(!target.resultRange && target.byteBegin < target.byteEnd);
            CHECK(target.side == SourceSide::Stage2 || target.side == SourceSide::Stage3);
        }
        CHECK(targets[0].byteBegin < targets[1].byteBegin);
    });

    suite.run("an undecided decision a recovered draft kept for no section counts without a stop", [] {
        auto file = test_support::choiceFile();
        expectConflicts(file, 2, 2);
        auto recorded = file.current().draft;
        recorded.decisions.emplace("recorded-for-no-section", Decision{});
        CHECK(test_support::replay(file, recorded) == Transition::Applied);
        CHECK(file.current().draft.decisions == recorded.decisions);
        CHECK(file.conflicts().stray == 1);
        expectConflicts(file, 3, 2);
        // Once both conflicts are resolved, only the stray decision is left to count.
        for (const std::size_t occurrence : {0U, 1U})
            CHECK(test_support::choose(file, SourceSide::Stage2, ChoiceAction::ResolveUsingSide, ChoiceScope::Section,
                                       occurrence)
                  == Transition::Applied);
        expectConflicts(file, 1, 0);
    });

    suite.run("a conflict with one end marker deleted counts and stops once", [] {
        auto file = test_support::markedFile();
        typeOrDelete(file, ">>>>>>> theirs\n", 0);
        CHECK(file.markers().blocks.size() == 1);
        expectConflicts(file, 2, 2);
        // An orphan marker line no launch block owns still counts and stops.
        typeOrDelete(file, ">>>>>>> typed\n", std::string::npos);
        expectConflicts(file, 3, 3);
    });

    suite.run("two conflicts joined into one marker block count and stop once each", [] {
        auto file = test_support::markedFile();
        // The first block's begin and separator join the second block's end.
        typeOrDelete(file, ">>>>>>> theirs\n", 0);
        typeOrDelete(file, "<<<<<<< ours\n", 1);
        CHECK(file.markers().blocks.size() == 1);
        expectConflicts(file, 2, 2);
    });

    suite.run("a typed marker block no launch block explains counts and stops once", [] {
        auto file = test_support::markedFile();
        typeOrDelete(file, "<<<<<<< typed\nmine\n=======\nyours\n>>>>>>> typed\n", std::string::npos);
        CHECK(file.markers().blocks.size() == 3);
        expectConflicts(file, 3, 3);
    });

    suite.run("utf16Offset counts UTF-16 units up to a byte offset and refuses one past the end", [] {
        const std::string text = "a\xc3\xa9\xf0\x9f\x98\x80z";
        CHECK(utf16Offset(text, 0) == 0);
        CHECK(utf16Offset(text, 1) == 1);
        CHECK(utf16Offset(text, 3) == 2);
        CHECK(utf16Offset(text, 7) == 4);
        CHECK(utf16Offset(text, text.size()) == 5);
        CHECK(utf16Offset(text, text.size() + 1) == -1);
    });

    return suite.report();
}

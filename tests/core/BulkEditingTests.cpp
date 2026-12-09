#include "core/EditingAssertions.h"

namespace {
void wholeFilePreviewsReplaceExactlyTheSelectedSource(SourceSide side)
{
    auto file = test_support::choiceFile();
    CHECK(file.editResult(1, {{0, 0}, "manual prefix\n"}) == Transition::Applied);
    const auto before = file.current();
    const auto preview = previewWholeFile(file, before.id, side);
    const auto &source = capturedSide(file, side);
    CHECK(preview.state == Transition::ConfirmationRequired && preview.before == before.draft.text);
    CHECK(preview.replacement == source.worktree.utf8 && preview.fileId == file.id());
    CHECK(preview.origin.sourceObjectId == source.objectId && !preview.contributions.empty()
          && !preview.differences.empty());
    CHECK(preview.note == WholeFileNote::Replace && preview.retainedDecisions == 0);
    CHECK(std::any_of(preview.differences.begin(), preview.differences.end(), [](const auto &difference) {
        return difference.result.begin == 0 && difference.result.end >= std::string("manual prefix\n").size();
    }));
    CHECK(applyWholeFile(file, preview) == Transition::ConfirmationRequired);
    CHECK(file.current().id == before.id && file.current().draft == before.draft);
    CHECK(applyWholeFile(file, preview, true) == Transition::Applied);
    const auto chosen = file.current().draft;
    CHECK(chosen.text == preview.replacement && preview.contributions.size() == chosen.decisions.size());
    for (const auto &contribution : preview.contributions) {
        CHECK(contribution.before == before.draft.decisions.at(contribution.source.contributionId));
        CHECK(chosen.decisions.at(contribution.source.contributionId) == contribution.after);
        CHECK(contribution.after
              == Decision{contribution.source.side == side ? DecisionValue::Accepted : DecisionValue::Ignored, {}});
    }
    CHECK(!file.publication().reviewed() && !file.publication().written() && !file.publication().staged());
    CHECK(file.undo(file.current().id) == Transition::Applied && file.current().draft == before.draft);
    CHECK(file.redo(file.current().id) == Transition::Applied && file.current().draft == chosen);
}

void alteredOrStaleWholeFileConfirmationCannotChangeTheDraft()
{
    auto file = test_support::choiceFile();
    const auto before = file.current();
    const auto preview = previewWholeFile(file, before.id, SourceSide::Stage3);
    for (const int field : {0, 1, 2}) {
        auto altered = preview;
        if (field == 0) altered.replacement += "hidden text\n";
        if (field == 1) altered.before = "different displayed result";
        if (field == 2) altered.contributions.front().after = {DecisionValue::Undecided, {}};
        CHECK(applyWholeFile(file, altered, true) == Transition::PreviewChanged);
        CHECK(file.current().id == before.id && file.current().draft == before.draft);
    }
    CHECK(file.editResult(before.id, {{0, 0}, "new manual edit\n"}) == Transition::Applied);
    const auto newer = file.current();
    CHECK(applyWholeFile(file, preview, true) == Transition::StaleRevision);
    CHECK(file.current().id == newer.id && file.current().draft == newer.draft);
}

void wholeFileReplacementRetainsRecoveredDecisionsWithoutSourceScopes()
{
    const auto source = test_support::choiceFile();
    const Draft legacy{"legacy manual result\n",
                       {{"legacy-left", {DecisionValue::Accepted, 3}}, {"legacy-right", {DecisionValue::Ignored, {}}}},
                       0};
    auto captured = sourcesOf(source);
    captured.launchResult.text = test_support::choiceText(legacy.text);
    FileSession file(source.id(), source.path(), legacy, {.snapshots = captured});
    const auto preview = previewWholeFile(file, 1, SourceSide::Stage3);
    CHECK(preview.state == Transition::ConfirmationRequired && preview.retainedDecisions == legacy.decisions.size());
    CHECK(preview.contributions.empty());
    CHECK(applyWholeFile(file, preview, true) == Transition::Applied);
    CHECK(file.current().draft.text == capturedSide(source, SourceSide::Stage3).worktree.utf8);
    CHECK(file.current().draft.decisions == legacy.decisions);
    CHECK(file.undo(file.current().id) == Transition::Applied && file.current().draft == legacy);
}

void choicesAndWholeFileReplacementUndoAndRedoInActionOrder()
{
    const std::string prefix = "manual prefix\n";
    const std::string earlier = "header\nbase left\nbridge one\nbase right\nbridge two\nbase conflict\ntail\n";
    auto file = test_support::batchFile();
    const auto sources = sourcesOf(file);
    const auto &right = capturedSide(file, SourceSide::Stage3).worktree.utf8;
    const auto conflict = targetFor(file, SourceSide::Stage2, ChoiceScope::Section, "left conflict\n");
    std::vector<Draft> steps{file.current().draft};
    CHECK(steps.back().text == earlier);
    CHECK(file.editResult(1, {{0, 0}, prefix}) == Transition::Applied);
    CHECK(file.current().draft.text == prefix + earlier);
    steps.push_back(file.current().draft);

    const auto ignore = previewChoice(file, file.current().id, conflict.source.contributionId, ChoiceAction::Ignore);
    CHECK(ignore.state == Transition::Applied);
    CHECK(applyChoice(file, ignore) == Transition::Applied);
    CHECK(file.current().draft.text == steps.back().text);
    expectDecision(file, conflict, kIgnored);
    steps.push_back(file.current().draft);

    const auto whole = previewWholeFile(file, file.current().id, SourceSide::Stage3);
    CHECK(whole.state == Transition::ConfirmationRequired);
    CHECK(whole.replacement == right);
    CHECK(applyWholeFile(file, whole, true) == Transition::Applied);
    CHECK(file.current().draft.text == right);
    CHECK(file.current().draft.text == "header\nbase left\nbridge one\nright only\nbridge two\nright conflict\ntail\n");
    for (const auto &contribution : whole.contributions) {
        const auto expected = Decision{
            contribution.source.side == SourceSide::Stage3 ? DecisionValue::Accepted : DecisionValue::Ignored, {}};
        CHECK(contribution.after == expected);
        CHECK(file.current().draft.decisions.at(contribution.source.contributionId) == expected);
    }
    steps.push_back(file.current().draft);
    replay(file, steps);

    CHECK(file.undo(file.current().id) == Transition::Applied);
    expectCurrent(file, steps[steps.size() - 2]);
    CHECK(file.canRedo());
    CHECK(applyWholeFile(file, whole, true) == Transition::StaleRevision);
    expectCurrent(file, steps[steps.size() - 2]);
    CHECK(file.editResult(file.current().id, {{0, 0}, "later\n"}) == Transition::Applied);
    CHECK(!file.canRedo());
    CHECK(file.current().draft.text == "later\n" + prefix + earlier);
    expectDecision(file, conflict, kIgnored);
    CHECK(sourcesOf(file) == sources);
}

}

int main()
{
    test_support::Suite suite("BulkEditingTests");
    for (const auto side : {SourceSide::Stage2, SourceSide::Stage3})
        suite.run(titled("whole-file previews describe and replace exactly the selected source", {name(side)}),
                  [=] { wholeFilePreviewsReplaceExactlyTheSelectedSource(side); });
    suite.run("altered or stale whole-file confirmation cannot change the draft",
              alteredOrStaleWholeFileConfirmationCannotChangeTheDraft);
    suite.run("whole-file replacement retains recovered decisions without source scopes",
              wholeFileReplacementRetainsRecoveredDecisionsWithoutSourceScopes);
    suite.run("choices and whole-file replacement undo and redo in action order",
              choicesAndWholeFileReplacementUndoAndRedoInActionOrder);
    return suite.report();
}

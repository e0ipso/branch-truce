// Resource limits: the text envelope at the line, payload and large-file boundaries.
#include "TestHarness.h"
#include "core/ResourceLimits.h"
#include "core/SessionFixtures.h"
#include <string>

using namespace branch_truce;
using test_support::lines;
using test_support::longestLines;

namespace {
// Empty results still retain decisions. Large keys test metadata accounting
// independently from the entry cap, and publication holds survive both limits.
void emptyHistoryIsBoundedAndKeepsProtectedRevisions(std::size_t keyBytes, std::size_t count)
{
    const std::string key(keyBytes, 'd');
    FileSession file("id", "file", {"", {{key, {}}}, 0});
    for (std::size_t i = 0; i < count; ++i) {
        const Decision decision{i % 2 ? DecisionValue::Ignored : DecisionValue::Accepted, {}};
        CHECK(file.replaceDraft(file.current().id, {"", {{key, decision}}, 0}) == Transition::Applied);
        if (i == 0) {
            CHECK(file.beginMarkResolved(2) == Transition::Applied);
            CHECK(file.recordCheckpoint(2, Outcome::Succeeded) == Transition::Applied);
            CHECK(file.recordWrite(2, Outcome::Succeeded) == Transition::Applied);
            CHECK(file.recordStage(2, Outcome::Succeeded, "object", "100644") == Transition::Applied);
        }
        if (i == 1) CHECK(file.recordCheckpoint(3, Outcome::Succeeded) == Transition::Applied);
    }
    CHECK(file.revision(1) && file.revision(2) && file.revision(3) && !file.revision(4));
    std::size_t undone = 0;
    while (file.canUndo()) {
        const auto before = file.current().draft;
        CHECK(file.undo(file.current().id) == Transition::Applied);
        CHECK(file.current().draft != before);
        ++undone;
    }
    CHECK(undone > 0 && undone < count);
    CHECK(file.redo(file.current().id) == Transition::Applied);
    CHECK(file.discardToCheckpoint(file.current().id) == Transition::Applied);
    CHECK(file.current().draft.decisions.at(key).value == DecisionValue::Ignored);
    CHECK(file.discardToStaged(file.current().id) == Transition::Applied);
    CHECK(file.current().draft.decisions.at(key).value == DecisionValue::Accepted);
}

void metadataAdmissionHasIndependentCountAndByteBoundaries()
{
    CHECK(!replacementFits("x", {0, 2}, {}));
    CHECK(!replacementFits("x", {1, 0}, {}));
    const std::string dense(kMaxIndexedLines, '\n');
    CHECK(partsFit(std::array{std::string_view(dense)}));
    CHECK(!partsFit(std::array{std::string_view(dense), std::string_view("x")}));
    CHECK(!partsFit(std::array{std::string_view(dense), std::string_view("\n")}));
    const auto file = test_support::choiceFile("left\n", "right\n");
    const auto &sources = *file.snapshots();
    if (!sources.stage2 || !sources.stage3) throw test_support::Failure("fixture sources are absent");
    const auto objectId = std::max(sources.stage2->objectId.size(), sources.stage3->objectId.size());
    const auto bytes = 4 * (512 + sources.path.size() + sources.provenance.sessionId.size() + objectId);
    CHECK(choiceTargets(sources, *file.algorithm(), {4, bytes}).size() == 4);
    for (const auto budget : {MetadataBudget{3, bytes}, MetadataBudget{4, bytes - 1}}) {
        bool refused = false;
        try {
            (void)choiceTargets(sources, *file.algorithm(), budget);
        } catch (const std::length_error &) {
            refused = true;
        }
        CHECK(refused);
    }
    std::map<std::string, Decision> decisions;
    for (std::size_t i = 0; i <= kMaxMetadataEntries; ++i) decisions.emplace(std::to_string(i), Decision{});
    FileSession held("metadata", "metadata", {"kept\n", std::move(decisions), 0});
    CHECK(held.support() == Support::OutsideApp && held.current().draft.text == "kept\n");
    CHECK(held.loadFailure() == LoadFailure{LoadFailureReason::MetadataTooLarge});
    CHECK(held.current().draft.decisions.size() == kMaxMetadataEntries + 1 && held.markers().count() == 0);
}

void denseCapturesKeepTheirBytesWhenComparisonMetadataIsRefused()
{
    // 8000 one-line sections: even with whole scopes, the four anchors of each
    // pass the metadata byte budget.
    constexpr std::size_t sections = 8000;
    std::string left;
    std::string right;
    for (std::size_t section = 0; section < sections; ++section) {
        const auto same = "same " + std::to_string(section) + "\n";
        left += same + "left " + std::to_string(section) + "\n";
        right += same + "right " + std::to_string(section) + "\n";
    }
    auto file = test_support::choiceFile(left, right);
    if (!file.snapshots() || !file.snapshots()->stage2 || !file.snapshots()->stage3)
        throw test_support::Failure("fixture sources are absent");
    const auto &captured = *file.snapshots();
    const auto objectId = std::max(captured.stage2->objectId.size(), captured.stage3->objectId.size());
    const auto entryBytes = 512 + captured.path.size() + captured.provenance.sessionId.size() + objectId;
    CHECK(sections * 4 * entryBytes > kMaxMetadataBytes);
    CHECK(file.support() == Support::LargeFile && file.markers().count() == 0);
    CHECK(file.loadLargeFile() == Transition::Applied && file.support() == Support::OutsideApp);
    CHECK(file.loadFailure() == LoadFailure{LoadFailureReason::MetadataTooLarge});
    CHECK(file.current().draft.text == left && file.snapshots()->launchResult.text.utf8 == left);
    const auto &snapshots = *file.snapshots();
    if (!snapshots.stage2 || !snapshots.stage3) throw test_support::Failure("fixture sources are absent");
    CHECK(snapshots.stage2->worktree.bytes == left && snapshots.stage3->worktree.bytes == right);
    CHECK(file.choices().empty() && !file.correspondence() && file.markers().count() == 0);
    CHECK(file.editResult(file.current().id, {{0, 0}, "manual"}) == Transition::Blocked);
}

void theLargeFileThresholdIsNotATextLimit()
{
    CHECK(assessText(lines(kLargeFileLines - 1)).limit == TextLimit::Within);
    CHECK(assessText(lines(kLargeFileLines)).limit == TextLimit::Within);
    CHECK(assessText(lines(kLargeFileLines + 1)).limit == TextLimit::Within);
}

void lineCountCountsAFinalLineWithoutANewline()
{
    CHECK(lineCount(lines(kLargeFileLines + 1)) == kLargeFileLines + 1 && lineCount("a\nb") == 2 && lineCount("") == 0);
}

void theLineLimitRejectsTheNextByte()
{
    const auto belowLine = std::string(kMaxLineBytes - 1, 'a');
    const auto atLine = std::string(kMaxLineBytes, 'a');
    const auto aboveLine = std::string(kMaxLineBytes + 1, 'a');
    CHECK(assessText(belowLine).limit == TextLimit::Within);
    CHECK(assessText(atLine).limit == TextLimit::Within);
    CHECK(assessText(aboveLine).limit == TextLimit::LineBytes);
    CHECK(withinTextEnvelope(atLine) && !withinTextEnvelope(aboveLine));
}

void thePayloadLimitRejectsTheNextLine()
{
    const auto fits = kMaxRecoveryPayloadBytes / kMaxLineBytes;
    const auto atPayload = longestLines(fits);
    const auto abovePayload = longestLines(fits + 1);
    CHECK(atPayload.size() == kMaxRecoveryPayloadBytes
          && abovePayload.size() == kMaxRecoveryPayloadBytes + kMaxLineBytes);
    CHECK(assessText(atPayload).limit == TextLimit::Within);
    CHECK(assessText(abovePayload).limit == TextLimit::RecoveryPayload);
    CHECK(withinTextEnvelope(atPayload) && !withinTextEnvelope(abovePayload));
}
}

int main()
{
    test_support::Suite suite("ResourceLimitsTests");
    suite.run("metadata count and bytes are admitted independently",
              metadataAdmissionHasIndependentCountAndByteBoundaries);
    suite.run("dense captures survive metadata refusal", denseCapturesKeepTheirBytesWhenComparisonMetadataIsRefused);
    suite.run("text around the large-file threshold stays within the envelope", theLargeFileThresholdIsNotATextLimit);
    suite.run("lineCount counts a final line without a newline", lineCountCountsAFinalLineWithoutANewline);
    suite.run("the line limit rejects the next byte", theLineLimitRejectsTheNextByte);
    suite.run("the payload limit rejects the next line", thePayloadLimitRejectsTheNextLine);
    suite.run("empty decision history obeys the entry cap",
              [] { emptyHistoryIsBoundedAndKeepsProtectedRevisions(1, kMaxHistoryEntries + 16); });
    suite.run("decision metadata consumes the byte budget before the entry cap",
              [] { emptyHistoryIsBoundedAndKeepsProtectedRevisions(2UL * 1024 * 1024, 140); });
    return suite.report();
}

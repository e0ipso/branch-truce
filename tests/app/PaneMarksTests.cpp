// Unit tests for PaneMarks: how regions, marker blocks and conflict passages rank into one mark per line.
#include "TestHarness.h"
#include "ui/PaneMarks.h"
#include <QGuiApplication>
#include <QVariantList>
#include <QVariantMap>

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    test_support::configure(argc, argv);
    test_support::Suite suite("pane-marks");
    suite.run("pane marks rank passages, regions and marker blocks", [] {
        branch_truce::PaneMarks marks;
        const QVariantList passages{QVariantMap{{"side", "stage2"},
                                                {"kind", "changed"},
                                                {"resultLineBegin", 1},
                                                {"resultLineEnd", 5},
                                                {"sourceLineBegin", 1},
                                                {"sourceLineEnd", 5}}};
        const auto contributions = [] {
            branch_truce::ComparisonContribution c;
            c.side = "stage2";
            c.state = "undecided";
            c.markersRemain = true;
            c.mapped = true;
            c.sourceLineBegin = 2;
            c.sourceLineEnd = 4;
            c.resultLineBegin = 2;
            c.resultLineEnd = 4;
            return QList<branch_truce::ComparisonContribution>{c};
        }();
        const QVariantList blocks{QVariantMap{{"resultLineBegin", 3},
                                              {"resultLineEnd", 4},
                                              {"folded", true},
                                              {"markerLines",
                                               QVariantList{QVariantMap{{"line", 3}, {"text", "<<<<<<<"}},
                                                            QVariantMap{{"line", 4}, {"text", ">>>>>>>"}}}}}};
        const auto result = marks.marks("result", passages, contributions, {}, blocks, {});
        const auto lines = result.value("lines").toMap();
        // The passage alone marks nothing: lines 1 and 4 have no region and no marker block.
        CHECK(!lines.contains("1") && !lines.contains("4"));
        CHECK(lines.value("2").toString() == "conflict");
        CHECK(lines.value("3").toString() == "markers");
        const auto source = marks.marks("stage2", passages, contributions, {}, blocks, {}).value("lines").toMap();
        CHECK(source.value("2").toString() == "conflict");
        CHECK(marks.folds(blocks, false).value("hidden").toList().size() == 1);
        CHECK(marks.folds(blocks, true).value("hidden").toList().isEmpty());
        auto ineligible = blocks;
        auto block = ineligible.first().toMap();
        block.insert("folded", false);
        ineligible[0] = block;
        CHECK(marks.folds(ineligible, false).value("hidden").toList().isEmpty());
    });
    suite.run("only Git's conflicts carry marks; merged ranges have none and decided conflicts keep theirs", [] {
        branch_truce::PaneMarks marks;
        const auto passage = [](const char *side, const char *kind, int first, int end) {
            return QVariantMap{{"side", side},
                               {"kind", kind},
                               {"resultLineBegin", first},
                               {"resultLineEnd", end},
                               {"sourceLineBegin", first},
                               {"sourceLineEnd", end}};
        };
        // Git merged the changes on lines 1 and 9, so they have no contribution.
        // Lines 3, 5 and 7 are three conflicts: open, resolved with the left
        // side and resolved with the right side.
        const QVariantList passages{passage("stage2", "changed", 1, 2), passage("stage3", "added", 9, 10),
                                    passage("stage2", "changed", 3, 4), passage("stage3", "changed", 3, 4),
                                    passage("stage2", "changed", 5, 6), passage("stage3", "changed", 7, 8)};
        const auto contribution = [](const char *side, const char *state, int line) {
            branch_truce::ComparisonContribution c;
            c.side = side;
            c.state = state;
            c.mapped = true;
            c.sourceLineBegin = c.resultLineBegin = line;
            c.sourceLineEnd = c.resultLineEnd = line + 1;
            return c;
        };
        const QList<branch_truce::ComparisonContribution> contributions{
            contribution("stage2", "undecided", 3), contribution("stage3", "undecided", 3),
            contribution("stage2", "accepted", 5),  contribution("stage3", "ignored", 5),
            contribution("stage3", "accepted", 7),  contribution("stage2", "ignored", 7)};
        const auto lines = [&](const QString &pane) {
            return marks.marks(pane, passages, contributions, {}, {}, {}).value("lines").toMap();
        };
        const auto result = lines("result");
        CHECK(!result.contains("1") && !result.contains("9"));
        CHECK(result.value("3").toString() == "conflict");
        CHECK(result.value("5").toString() == "accepted" && result.value("7").toString() == "accepted");
        const auto left = lines("stage2");
        CHECK(!left.contains("1") && left.value("3").toString() == "conflict");
        CHECK(left.value("5").toString() == "accepted" && left.value("7").toString() == "ignored");
        const auto right = lines("stage3");
        CHECK(!right.contains("9") && right.value("3").toString() == "conflict");
        CHECK(right.value("5").toString() == "ignored" && right.value("7").toString() == "accepted");
        // No pane gives the conflict role to any line but the open conflict's.
        for (const auto &pane : {result, left, right})
            for (auto it = pane.cbegin(); it != pane.cend(); ++it)
                CHECK(it.value().toString() != "conflict" || it.key() == "3");
        // The earlier version has no conflicts, so its pane has no marks.
        const QVariantList earlier{passage("earlier", "changed", 1, 2), passage("earlier", "source-only", 4, 5),
                                   passage("earlier", "result-only", 6, 6)};
        const auto context = marks.marks("earlier", earlier, contributions, {}, {}, {});
        CHECK(context.value("lines").toMap().isEmpty() && context.value("gaps").toMap().isEmpty());
    });
    suite.run("a gap marks only the empty end of a passage that carries a conflict", [] {
        branch_truce::PaneMarks marks;
        const auto passage = [](const char *side, const char *kind, int sourceBegin, int sourceEnd, int resultBegin,
                                int resultEnd) {
            return QVariantMap{{"side", side},
                               {"kind", kind},
                               {"sourceLineBegin", sourceBegin},
                               {"sourceLineEnd", sourceEnd},
                               {"resultLineBegin", resultBegin},
                               {"resultLineEnd", resultEnd}};
        };
        // Git merged the result-only line 3 and the right's deletion at result line 9, so
        // they leave no gap. The left deleted what the right changed at result line 6,
        // the right's line 12 is missing from the result inside a conflict, and the left
        // misses line 15 of a marker block: those empty ends are gaps.
        const QVariantList passages{
            passage("stage2", "result-only", 3, 3, 3, 4), passage("stage3", "source-only", 9, 10, 9, 9),
            passage("stage2", "result-only", 6, 6, 6, 7), passage("stage3", "source-only", 12, 13, 12, 12),
            passage("stage2", "result-only", 15, 15, 15, 16)};
        const auto contribution = [](const char *side, int sourceBegin, int sourceEnd) {
            branch_truce::ComparisonContribution c;
            c.side = side;
            c.state = "undecided";
            c.sourceLineBegin = sourceBegin;
            c.sourceLineEnd = sourceEnd;
            return c;
        };
        const QList<branch_truce::ComparisonContribution> contributions{contribution("stage2", 6, 6),
                                                                        contribution("stage3", 12, 13)};
        const QVariantList blocks{QVariantMap{{"resultLineBegin", 14}, {"resultLineEnd", 18}}};
        const auto gaps = [&](const QString &pane) {
            return marks.marks(pane, passages, contributions, {}, blocks, {}).value("gaps").toMap().keys();
        };
        CHECK(gaps("stage2") == (QStringList{"15", "6"}));
        CHECK(gaps("result") == QStringList{"12"});
        CHECK(gaps("stage3").isEmpty());
    });
    return suite.report();
}

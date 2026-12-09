// Unit tests for PaneMarks: how passages, regions and marker blocks rank into one mark per line.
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
        CHECK(lines.value("1").toString() == "changed");
        CHECK(lines.value("2").toString() == "conflict");
        CHECK(lines.value("3").toString() == "markers");
        CHECK(lines.value("4").toString() == "changed");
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
    suite.run("only Git's conflicts take the conflict role; merged ranges keep their kind and decided ones theirs", [] {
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
        CHECK(result.value("1").toString() == "changed" && result.value("9").toString() == "added");
        CHECK(result.value("3").toString() == "conflict");
        CHECK(result.value("5").toString() == "accepted" && result.value("7").toString() == "accepted");
        const auto left = lines("stage2");
        CHECK(left.value("1").toString() == "changed" && left.value("3").toString() == "conflict");
        CHECK(left.value("5").toString() == "accepted" && left.value("7").toString() == "ignored");
        const auto right = lines("stage3");
        CHECK(right.value("9").toString() == "added" && right.value("3").toString() == "conflict");
        CHECK(right.value("5").toString() == "ignored" && right.value("7").toString() == "accepted");
        // No pane gives the conflict role to any line but the open conflict's.
        for (const auto &pane : {result, left, right})
            for (auto it = pane.cbegin(); it != pane.cend(); ++it)
                CHECK(it.value().toString() != "conflict" || it.key() == "3");
    });
    return suite.report();
}

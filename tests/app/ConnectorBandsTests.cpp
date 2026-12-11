// Unit tests for ConnectorBands: which bands show for two laid-out panes and where their ends attach.
#include "TestHarness.h"
#include "TextPane.h"
#include "ui/ConnectorBands.h"
#include "ui/PaneMarks.h"
#include <QFont>
#include <QGuiApplication>
#include <QVariantList>
#include <QVariantMap>

using namespace text_pane;

namespace {
QVariantMap passage(const char *kind, int sourceBegin, int sourceEnd, int resultBegin, int resultEnd)
{
    return {{"side", "stage2"},
            {"kind", kind},
            {"sourceLineBegin", sourceBegin},
            {"sourceLineEnd", sourceEnd},
            {"resultLineBegin", resultBegin},
            {"resultLineEnd", resultEnd}};
}
branch_truce::ComparisonContribution contribution(const char *state, int sourceBegin, int sourceEnd)
{
    branch_truce::ComparisonContribution c;
    c.side = "stage2";
    c.state = state;
    c.sourceLineBegin = sourceBegin;
    c.sourceLineEnd = sourceEnd;
    return c;
}
// Each band as "kind source begin-end>result begin-end".
QStringList bandLines(const branch_truce::ConnectorBands &bands)
{
    QStringList lines;
    for (const auto &value : bands.bands()) {
        const auto band = value.toMap();
        lines.append(QStringLiteral("%1 %2-%3>%4-%5")
                         .arg(band.value("kind").toString())
                         .arg(band.value("sourceBegin").toInt())
                         .arg(band.value("sourceEnd").toInt())
                         .arg(band.value("resultBegin").toInt())
                         .arg(band.value("resultEnd").toInt()));
    }
    return lines;
}
}

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    test_support::configure(argc, argv);
    test_support::Suite suite("connector-bands");
    suite.run("connector bands clip offscreen and follow layout", [] {
        Pane source(QStringLiteral("one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten"), {});
        Pane result(QStringLiteral("one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten"), {});
        branch_truce::ConnectorBands bands;
        bands.setSide(QStringLiteral("stage2"));
        bands.setSourceBlocks(&source.blocks);
        bands.setResultBlocks(&result.blocks);
        bands.setViewportHeight(source.blocks.yAtLine(4));
        bands.setPassages({passage("changed", 2, 3, 2, 3), passage("changed", 9, 10, 9, 10)});
        bands.setContributions({contribution("accepted", 2, 3), contribution("undecided", 9, 10)});
        CHECK(bands.bands().size() == 2);
        CHECK(bands.visibleBands().size() == 1);
        CHECK(bands.visibleBands().first().toMap().value("kind").toString() == "accepted");
        bands.setMarkerBlocks({QVariantMap{{"resultLineBegin", 2}, {"resultLineEnd", 4}}});
        bands.setFold(QVariantMap{{"rows", QVariantMap{{"2", QVariantMap{{"last", 3}}}}}});
        const auto folded = bands.bands().first().toMap();
        CHECK(folded.value("kind").toString() == "conflict");
        CHECK(folded.value("resultBegin").toInt() == 2 && folded.value("resultEnd").toInt() == 4);
        bands.setFold({});
        bands.setMarkerBlocks({});
        const qreal scroll = source.blocks.yAtLine(8);
        bands.setSourceScroll(scroll);
        bands.setResultScroll(scroll);
        CHECK(bands.visibleBands().size() == 1);
        CHECK(bands.visibleBands().first().toMap().value("sourceBegin").toInt() == 9);
        const qreal before = bands.visibleBands().first().toMap().value("sourceTop").toReal();
        auto font = source.editor->property("font").value<QFont>();
        font.setPointSizeF(font.pointSizeF() * 1.5);
        CHECK(source.editor->setProperty("font", font));
        QCoreApplication::processEvents();
        CHECK(!bands.visibleBands().isEmpty());
        CHECK(!near(before, bands.visibleBands().first().toMap().value("sourceTop").toReal()));
    });
    suite.run("curved ribbon hover follows full unequal attachment ends", [] {
        Pane source(QStringLiteral("one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten"), {});
        Pane result(QStringLiteral("one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten"), {});
        branch_truce::ConnectorBands bands;
        bands.setSide("stage2");
        bands.setSourceBlocks(&source.blocks);
        bands.setResultBlocks(&result.blocks);
        bands.setViewportHeight(result.blocks.yAtLine(10));
        bands.setPassages({passage("changed", 2, 4, 7, 8)});
        bands.setContributions({contribution("undecided", 2, 4)});
        CHECK(bands.visibleBands().size() == 1);
        const auto band = bands.visibleBands().first().toMap();
        const auto st = band.value("sourceTop").toReal(), sb = band.value("sourceBottom").toReal();
        const auto rt = band.value("resultTop").toReal(), rb = band.value("resultBottom").toReal();
        CHECK(sb > st && rb > rt && rt > sb);
        // At t=1/4, midpoint-control cubic x is 0.296875w and y
        // interpolation is 0.15625. This point is above the straight wedge.
        const qreal width = 40, x = width * 0.296875;
        const qreal top = st + (rt - st) * 0.15625;
        const qreal bottom = sb + (rb - sb) * 0.15625;
        for (const bool left : {true, false}) {
            const auto at = [&](qreal px, qreal py) { return bands.bandAt(left ? px : width - px, py, width, left); };
            CHECK(!at(x, top + (bottom - top) * 0.1).isEmpty());
            CHECK(at(x, top - 1).isEmpty());
            CHECK(!at(0, st).isEmpty() && !at(0, sb).isEmpty());
            CHECK(!at(width, rt).isEmpty() && !at(width, rb).isEmpty());
            CHECK(at(-1, st).isEmpty() && at(width + 1, rt).isEmpty());
            CHECK(at(x, -1).isEmpty());
        }
    });
    suite.run("only conflicts get bands, and a pane's gaps are the empty ends of its bands", [] {
        branch_truce::ConnectorBands bands;
        bands.setSide("stage2");
        // Git merged lines 1, 3 and 4 and the deletion at result line 6, so they get no band.
        // Line 5 is an open conflict, line 8 a deletion the left side decided, line 10 an equal
        // line whose acceptance splits it from its equal neighbour 11, and line 13 meets a
        // marker block.
        const QVariantList passages{passage("changed", 1, 2, 1, 2),        passage("result-only", 3, 3, 3, 5),
                                    passage("source-only", 4, 5, 6, 6),    passage("changed", 5, 6, 7, 8),
                                    passage("result-only", 8, 8, 9, 10),   passage("equal", 10, 12, 11, 13),
                                    passage("result-only", 13, 13, 14, 15)};
        const QList<branch_truce::ComparisonContribution> contributions{
            contribution("undecided", 5, 6), contribution("accepted", 8, 8), contribution("accepted", 10, 11)};
        const QVariantList blocks{QVariantMap{{"resultLineBegin", 14}, {"resultLineEnd", 16}}};
        bands.setPassages(passages);
        bands.setContributions(contributions);
        bands.setMarkerBlocks(blocks);
        CHECK(
            bandLines(bands)
            == (QStringList{"conflict 5-6>7-8", "accepted 8-8>9-10", "accepted 10-11>11-12", "conflict 13-13>14-15"}));
        // The pane draws a gap rule where a band ends on an empty range, and nowhere else.
        const branch_truce::PaneMarks marks;
        const auto lines = marks.marks("stage2", passages, contributions, {}, blocks, {});
        CHECK(lines.value("gaps").toMap().keys() == (QStringList{"13", "8"}));
        CHECK(lines.value("lines").toMap().keys() == (QStringList{"10", "5"}));
    });
    suite.run("a band joins only its conflict's source lines to its marker block or its result lines", [] {
        // The right side of a diff3 merge: Git wrote the block on result lines 4-13 and merged
        // lines 1-3 cleanly. The side's conflict is its lines 4-5, which Git copied to result
        // lines 11-12. The ambiguous passage pairs the clean line 3 with result lines 3-10, so it
        // meets the block but holds no line of the conflict.
        branch_truce::ConnectorBands bands;
        bands.setSide("stage3");
        const auto right = [](QVariantMap passage) {
            passage.insert("side", "stage3");
            return passage;
        };
        const QVariantList passages{right(passage("equal", 1, 3, 1, 3)), right(passage("ambiguous", 3, 4, 3, 11)),
                                    right(passage("equal", 4, 6, 11, 13)), right(passage("result-only", 6, 6, 13, 14)),
                                    right(passage("equal", 6, 7, 14, 15))};
        const auto scope = [](const char *side, const char *state, int sourceBegin, int sourceEnd, int resultBegin,
                              int resultEnd) {
            auto c = contribution(state, sourceBegin, sourceEnd);
            c.side = side;
            c.section = "conflict";
            c.mapped = true;
            c.resultLineBegin = resultBegin;
            c.resultLineEnd = resultEnd;
            return c;
        };
        const QList<branch_truce::ComparisonContribution> open{scope("stage3", "undecided", 4, 6, 11, 13)};
        const QVariantList blocks{QVariantMap{{"resultLineBegin", 4}, {"resultLineEnd", 14}}};
        bands.setPassages(passages);
        bands.setContributions(open);
        bands.setMarkerBlocks(blocks);
        CHECK_EQ(bandLines(bands), (QStringList{"conflict 4-6>11-13", "conflict 6-6>13-14"}));
        const branch_truce::PaneMarks marks;
        const auto shown = marks.marks("stage3", passages, open, {}, blocks, {});
        CHECK_EQ(shown.value("gaps").toMap().keys(), QStringList{"6"});
        CHECK_EQ(shown.value("lines").toMap().keys(), (QStringList{"4", "5"}));
        // Folded, the passages that meet the block's row share one band from the conflict's lines.
        bands.setFold(QVariantMap{{"rows", QVariantMap{{"4", QVariantMap{{"last", 13}}}}}});
        CHECK_EQ(bandLines(bands), QStringList{"conflict 4-6>4-14"});
        // Use left replaces the block with the left lines, now result lines 4-5. The right side's
        // ignored lines join them; its passage still holds the clean line 3 on both sides.
        bands.setFold({});
        bands.setMarkerBlocks({});
        bands.setPassages({right(passage("equal", 1, 3, 1, 3)), right(passage("ambiguous", 3, 6, 3, 6)),
                           right(passage("equal", 6, 7, 6, 7))});
        bands.setContributions({scope("stage3", "ignored", 4, 6, 6, 6), scope("stage2", "accepted", 3, 5, 4, 6)});
        CHECK_EQ(bandLines(bands), QStringList{"ignored 4-6>4-6"});
    });
    return suite.report();
}

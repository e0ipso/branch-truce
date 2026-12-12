// Observable joined rows, result actions and rejection of stale comparison targets.
#include "TestHarness.h"
#include "app/ComparisonPresentation.h"
#include "ui/PaneMarks.h"
#include <QCoreApplication>
#include <QPersistentModelIndex>
#include <QSignalSpy>

using namespace branch_truce;
namespace {
ComparisonContribution contribution(const char *id, const char *side, const char *scope, int first = 2, int end = 4)
{
    ComparisonContribution c;
    c.id = id;
    c.side = side;
    c.scope = scope;
    c.section = "section";
    c.label = QString::fromLatin1(id);
    c.state = "undecided";
    c.sourceLineBegin = c.resultLineBegin = first;
    c.sourceLineEnd = c.resultLineEnd = end;
    c.available = c.combinationAvailable = c.mapped = true;
    return c;
}
ComparisonPresentation::Data data()
{
    ComparisonPresentation::Data d;
    d.fileId = "file";
    d.revision = "1";
    d.correspondence = "alignment";
    d.contributions = {contribution("left-line", "stage2", "line", 3, 4), contribution("right", "stage3", "section"),
                       contribution("left", "stage2", "section"), contribution("right-line", "stage3", "line", 2, 3)};
    return d;
}
}
int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    test_support::Suite suite("ComparisonPresentationTests");
    suite.run("source rows join contributions by identity regardless of input position", [] {
        ComparisonPresentation p;
        auto d = data();
        auto detached = contribution("detached", "stage2", "line", 7, 7);
        detached.section = "other";
        d.contributions.prepend(detached);
        p.publish(d);
        CHECK(p.leftRows().size() == 2 && p.rightRows().size() == 1);
        CHECK(p.leftRows()[0].choice.id == "left" && p.leftRows()[0].extras[0].id == "left-line");
        CHECK(p.rightRows()[0].choice.id == "right" && p.rightRows()[0].extras[0].id == "right-line");
        CHECK(p.leftRows()[1].line == 7 && p.leftRows()[1].end == 7 && p.leftRows()[1].extras.isEmpty());
        CHECK(p.targetAt("stage2", 7).value("contributionId") == "detached");
        CHECK(p.targetAt("result", 7).value("contributionId") == "detached");
        CHECK(p.choiceTarget("missing").isEmpty());
    });
    suite.run("result sections retain one-sided mappings, decisions and each conflict's actions", [] {
        ComparisonPresentation p;
        auto d = data();
        d.contributions[2].mapped = false;
        d.markerBlocks = {
            QVariantMap{{"resultLineBegin", 1},
                        {"resultLineEnd", 6},
                        {"folded", true},
                        {"sections", QStringList{"section"}},
                        {"markerLines", QVariantList{QVariantMap{{"line", 1}}, QVariantMap{{"line", 5}}}}}};
        p.publish(d);
        // The four actions sit on the opening marker line, folded or shown.
        const auto actions = p.resultSections(false).value("actions").toMap();
        CHECK(actions.keys() == QStringList{"1"} && actions.value("1").toList().size() == 1);
        const auto conflict = actions.value("1").toList()[0].toMap();
        CHECK(conflict.value("section") == "section" && conflict.value("label") == "left and right");
        CHECK(conflict.value("left") == "left" && conflict.value("right") == "right");
        CHECK(conflict.value("useLeft").toBool() && conflict.value("useRight").toBool());
        CHECK(conflict.value("both").toBool() && conflict.value("edit") == "left");
        CHECK(conflict.value("open").toBool());
        CHECK(p.conflicts().value("section") == conflict);
        CHECK(p.resultSections(true).value("actions") == actions);
        d.contributions[2].state = "accepted";
        d.contributions[1].state = "ignored";
        p.publish(d);
        // The source panes offer no actions for a conflict without an undecided side.
        CHECK(!p.conflicts().value("section").toMap().value("open").toBool());
        const auto decisions = p.resultSections(false).value("decisions").toMap();
        CHECK(decisions.value("1").toMap().value("label") == "Left accepted, Right ignored");
        CHECK(decisions.value("1").toMap().value("state") == "accepted");
        d.contributions[1].state = "manual";
        d.contributions.removeAt(2);
        p.publish(d);
        CHECK(p.resultSections(true).value("decisions").toMap().value("2").toMap().value("label")
              == "Right edited by hand");
        d.contributions[1].mapped = false;
        p.publish(d);
        CHECK(p.resultSections(false).value("decisions").toMap().isEmpty());
    });
    suite.run("current conflict projects the section at or after the result line from the current snapshot", [] {
        ComparisonPresentation p;
        auto d = data();
        d.contributions[2].sourceLineBegin = 6;
        d.contributions[2].sourceLineEnd = 8;
        auto nextLeft = contribution("next-left", "stage2", "section", 10, 12);
        auto nextRight = contribution("next-right", "stage3", "section", 11, 13);
        nextLeft.section = nextRight.section = "next";
        d.contributions.append({nextLeft, nextRight});
        p.publish(d);
        const auto active = p.activeConflict(3, p.generation());
        CHECK(active.value("section") == "section");
        const auto ranges = active.value("ranges").toMap();
        CHECK(ranges.value("result").toList() == (QVariantList{QVariantList{2, 4}}));
        CHECK(ranges.value("stage2").toList() == (QVariantList{QVariantList{6, 8}}));
        CHECK(ranges.value("stage3").toList() == (QVariantList{QVariantList{2, 4}}));
        CHECK(p.accepts(active) && active.value("generation") == p.generation());
        CHECK(p.activeConflict(1, p.generation()).value("section") == "section");
        CHECK(p.activeConflict(5, p.generation()).value("ranges").toMap().value("result").toList()
              == (QVariantList{QVariantList{10, 13}}));
        CHECK(p.activeConflict(14, p.generation()) == active);

        p.publish(d);
        CHECK(!p.accepts(active));
        CHECK(p.activeConflict(1, active.value("generation").toString()).isEmpty());
        CHECK(p.activeConflict(1, p.generation()).value("section") == "section");
        p.publish({});
        CHECK(p.activeConflict(1, p.generation()).isEmpty());
    });
    suite.run("current conflict keeps a source boundary and omits the missing side of a marker section", [] {
        ComparisonPresentation p;
        const PaneMarks marks;
        auto d = data();
        d.contributions.removeAt(1);
        auto &left = d.contributions[1];
        left.sourceLineBegin = left.sourceLineEnd = 7;
        left.mapped = left.available = false;
        d.markerBlocks = {
            QVariantMap{{"resultLineBegin", 1}, {"resultLineEnd", 6}, {"sections", QStringList{"section"}}}};
        d.passages = {QVariantMap{{"side", "stage3"},
                                  {"kind", "changed"},
                                  {"resultLineBegin", 2},
                                  {"resultLineEnd", 3},
                                  {"sourceLineBegin", 8},
                                  {"sourceLineEnd", 9}}};
        p.publish(d);
        const auto active = p.activeConflict(5, p.generation());
        const auto ranges = active.value("ranges").toMap();
        CHECK(ranges.value("result").toList() == (QVariantList{QVariantList{1, 6}}));
        CHECK(marks.gap(ranges.value("stage2").toList(), 7));
        CHECK(!ranges.contains("stage3") && !ranges.contains("earlier"));
    });
    suite.run("current conflict preserves a zero-width result span and omits an unmapped result", [] {
        ComparisonPresentation p;
        const PaneMarks marks;
        auto d = data();
        d.contributions[1].resultLineEnd = d.contributions[1].resultLineBegin;
        d.contributions[2].resultLineEnd = d.contributions[2].resultLineBegin;
        p.publish(d);
        auto active = p.activeConflict(2, p.generation());
        CHECK(active.value("section") == "section");
        CHECK(marks.gap(active.value("ranges").toMap().value("result").toList(), 2));

        d.contributions[1].mapped = d.contributions[2].mapped = false;
        p.publish(d);
        active = p.activeConflict(2, p.generation());
        CHECK(active.value("section") == "section");
        CHECK(active.value("ranges").toMap().size() == 2);
        CHECK(!active.value("ranges").toMap().contains("result"));
    });
    suite.run("revision and correspondence swaps reject cached decorations and navigation ranges", [] {
        ComparisonPresentation p;
        PaneMarks marks;
        marks.setPresentation(&p);
        auto d = data();
        p.publish(d);
        const auto old = p.choiceTarget("left");
        CHECK(p.accepts(old));
        CHECK(!marks.current("stage2", old, p.fileId(), {}, p.contributions(), nullptr).isEmpty());
        auto navigation = old;
        navigation.remove("generation");
        for (const auto &change : {QStringLiteral("alignment"), QStringLiteral("revision"), QStringLiteral("file")}) {
            d = data();
            if (change == "alignment") d.correspondence = "next";
            if (change == "revision") d.revision = "2";
            if (change == "file") d.fileId = "other";
            p.publish(d);
            CHECK(!p.accepts(old) && !p.accepts(navigation));
            CHECK(marks.current("stage2", navigation, p.fileId(), {}, p.contributions(), nullptr).isEmpty());
        }
    });
    suite.run("unchanged source commands and result offers keep their notification identity", [] {
        ComparisonPresentation p;
        PaneMarks marks;
        CHECK(marks.fold().contains("hidden") && marks.sections().contains("actions"));
        CHECK(marks.lineMarks().value("result").toMap().contains("lines"));
        marks.setPresentation(&p);
        auto d = data();
        p.publish(d);
        QSignalSpy left(&p, &ComparisonPresentation::leftRowsChanged),
            right(&p, &ComparisonPresentation::rightRowsChanged);
        QSignalSpy sections(&marks, &PaneMarks::sectionsChanged), folds(&marks, &PaneMarks::foldChanged);
        const auto leftRows = p.leftRows(), rightRows = p.rightRows();
        d.revision = "2";
        p.publish(d);
        CHECK(p.leftRows() == leftRows && p.rightRows() == rightRows);
        CHECK(left.isEmpty() && right.isEmpty() && sections.isEmpty() && folds.isEmpty());
        p.publish({});
        CHECK(p.contributions().isEmpty() && p.leftRows().isEmpty() && p.rightRows().isEmpty());
        CHECK(!p.accepts({}));
        CHECK(left.size() == 1 && right.size() == 1);
    });
    suite.run("source row updates retain indexes and publish current commands before notifications", [] {
        ComparisonPresentation p;
        auto d = data();
        p.publish(d);
        auto *model = p.leftRowModel();
        CHECK(model->rowCount() == p.leftRows().size());
        const QPersistentModelIndex retained(model->index(0, 0));
        QSignalSpy resets(model, &QAbstractItemModel::modelReset);
        QSignalSpy updates(model, &QAbstractItemModel::dataChanged);
        QObject::connect(model, &QAbstractItemModel::dataChanged, &p, [&] {
            CHECK(p.revision() == "2");
            CHECK(p.choiceTarget("left-line").value("revision") == "2");
            CHECK(model->data(retained, Qt::UserRole + 1).value<ComparisonRow>() == p.leftRows().first());
            CHECK(p.rightRowModel()->data(p.rightRowModel()->index(0, 0), Qt::UserRole + 1).value<ComparisonRow>()
                  == p.rightRows().first());
        });
        d.revision = "2";
        d.contributions[0].resultUtf16Begin = 17;
        d.contributions[0].available = false;
        p.publish(d);
        CHECK(retained.isValid() && resets.isEmpty() && updates.size() == 1);
        CHECK(!model->data(retained, Qt::UserRole + 1).value<ComparisonRow>().extras.first().available);
        d.fileId = "other";
        p.publish(d);
        CHECK(!retained.isValid() && resets.size() == 1);
        p.publish({});
        CHECK(model->rowCount() == 0 && resets.size() == 2);
    });
    return suite.report();
}

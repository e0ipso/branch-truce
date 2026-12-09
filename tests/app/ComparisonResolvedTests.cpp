// Resolved conflicts in the result: their bands, Change and Undo, and the rows they share
// with open conflicts; and the boundary rule of a deletion in a source pane.
#include "ComparisonCases.h"
#include "ComparisonEditor.h"
#include "ComparisonGeometry.h"
#include "ComparisonTextProbes.h"
#include "fixtures/AppSession.h"
#include "fixtures/Await.h"
#include <algorithm>
#include <cmath>
#include <functional>

using test_support::commandResult;

using namespace comparison_scene;

namespace {
QString named(const char *prefix, const std::string &id) { return QLatin1String(prefix) + QString::fromStdString(id); }

// The visible item named name, or null.
QQuickItem *shown(Fixture &fixture, const QString &name)
{
    return test_support::visualItem(fixture.window->contentItem(), name, true);
}

// Waits until the visible item named name is present or, without want, gone.
void expectShown(Fixture &fixture, const QString &name, bool want)
{
    settleFor(name.toStdString() + (want ? " shown" : " hidden"), [&] { return !!shown(fixture, name) == want; });
}

QString bandLabel(Fixture &fixture, const ChoiceTarget &target)
{
    const auto name = named("resultResolvedLabel-", target.section);
    expectShown(fixture, name, true);
    return shown(fixture, name)->property("text").toString();
}

// Previews action on the occurrence-th section scope of side through the one
// choice path the Result actions use, and applies it, confirming any replacement.
void decide(Application &controller, Fixture &fixture, SourceSide side, ChoicePreviewFlow::Action action,
            std::size_t occurrence = 0)
{
    const auto &target = test_support::choiceTarget(fixture.file(), side, ChoiceScope::Section, occurrence);
    CHECK(test_support::previewResult(
        controller,
        controller.choices()->previewChoice("choices", QString::number(fixture.file().current().id),
                                            QString::fromStdString(target.source.contributionId), action)));
    CHECK(commandResult(controller, controller.choices()->applyChoice(true)));
    fixture.settleCommand();
}

// The labels of the visible folded conflict rows.
QStringList rowLabels(Fixture &fixture)
{
    QStringList labels;
    const std::function<void(QQuickItem *)> visit = [&](QQuickItem *item) {
        if (!item->isVisible()) return;
        if (item->objectName().startsWith(QLatin1String("resultConflictRow-")))
            labels.append(item->property("text").toString());
        for (auto *child : item->childItems()) visit(child);
    };
    visit(fixture.window->contentItem());
    return labels;
}

QRectF sceneRect(QQuickItem *item) { return item->mapRectToScene(item->boundingRect()); }

// Waits until the visible item named name lies inside the Result viewport and can be clicked.
QQuickItem *expectInView(Fixture &fixture, const QString &name)
{
    auto *viewport = fixture.item("resultViewport");
    settleFor(name.toStdString() + " inside the Result viewport", [&] {
        auto *item = shown(fixture, name);
        return item && sceneRect(viewport).contains(sceneRect(item)) && test_support::reachable(fixture.window, item);
    });
    return shown(fixture, name);
}

// The object names of the four Result actions of the occurrence-th section of the conflict.
QStringList actionNames(Fixture &fixture, std::size_t occurrence)
{
    const auto left = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section, occurrence)
                          .source.contributionId;
    const auto right = test_support::choiceTarget(fixture.file(), SourceSide::Stage3, ChoiceScope::Section, occurrence)
                           .source.contributionId;
    return {named("resultUseLeft-", left), named("resultUseRight-", right), named("resultBoth-", left),
            named("resultEdit-", left)};
}

// The object names of extra, then of the label, Change and Undo of section's resolved band.
QStringList bandParts(const std::string &section, QStringList extra = {})
{
    for (const auto *prefix : {"resultResolved-", "resultChange-", "resultUndo-"}) extra.append(named(prefix, section));
    return extra;
}

// Waits until every item named in parts and in others is in the Result viewport, and checks
// that no item named in parts covers one named in others.
void expectClear(Fixture &fixture, const QStringList &parts, const QStringList &others)
{
    for (const auto &part : parts) {
        const auto rect = sceneRect(expectInView(fixture, part));
        for (const auto &name : others) CHECK(!rect.intersects(sceneRect(expectInView(fixture, name))));
    }
}

// The visible items whose object names start with prefix.
QList<QQuickItem *> shownWith(Fixture &fixture, const QString &prefix)
{
    QList<QQuickItem *> items;
    const std::function<void(QQuickItem *)> visit = [&](QQuickItem *item) {
        if (!item->isVisible()) return;
        if (item->objectName().startsWith(prefix)) items.append(item);
        for (auto *child : item->childItems()) visit(child);
    };
    visit(fixture.window->contentItem());
    return items;
}

void addResolvedBandCases(Group &scenes)
{
    scenes.run("a partly decided conflict names its sides, and Undo is offered only for the newest decision", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller, test_support::markedFile());
        settlePanes(fixture);
        const auto first = test_support::choiceTarget(fixture.file(), SourceSide::Stage3, ChoiceScope::Section);
        const auto second = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section, 1);
        // Ignoring the left side decides it and leaves the right side open, so the
        // folded row names both and no band shows yet.
        decide(controller, fixture, SourceSide::Stage2, ChoicePreviewFlow::Action::Ignore);
        settleFor("the partly decided row label", [&] {
            const auto labels = rowLabels(fixture);
            return labels.size() == 2 && labels[0].startsWith(QStringLiteral("Decided: "))
                && labels[0].contains(QStringLiteral(" · Open: "))
                && labels[1] == QStringLiteral("Unresolved conflict");
        });
        CHECK(!shown(fixture, named("resultResolved-", first.section)));
        CHECK(shown(fixture, named("resultUseRight-", first.source.contributionId)));
        // Use right decides the open side; the conflict is resolved, and its Undo
        // takes back the newest history entry.
        decide(controller, fixture, SourceSide::Stage3, ChoicePreviewFlow::Action::ResolveUsingSide);
        CHECK(bandLabel(fixture, first).startsWith(QStringLiteral("Resolved: ")));
        expectShown(fixture, named("resultUndo-", first.section), true);
        // Resolving the second conflict makes its decision the newest, so only it offers Undo.
        decide(controller, fixture, SourceSide::Stage2, ChoicePreviewFlow::Action::CombineLeftFirst, 1);
        CHECK(bandLabel(fixture, second).startsWith(QStringLiteral("Both: ")));
        expectShown(fixture, named("resultUndo-", second.section), true);
        // The Both band, the longest label, keeps its label, Change and Undo in view.
        for (const auto *prefix : {"resultResolved-", "resultChange-", "resultUndo-"})
            expectInView(fixture, named(prefix, second.section));
        expectShown(fixture, named("resultUndo-", first.section), false);
        CHECK(shown(fixture, named("resultChange-", first.section)));
        // The band's Undo reopens the second conflict with its actions; the first
        // conflict's decision is the newest again.
        const auto resolved = fixture.text();
        click(fixture, named("resultUndo-", second.section).toUtf8().constData());
        expectShown(fixture, named("resultResolved-", second.section), false);
        expectShown(fixture, named("resultUseLeft-", second.source.contributionId), true);
        expectShown(fixture, named("resultUndo-", first.section), true);
        CHECK(fixture.text() != resolved && fixture.file().conflictCount() == 1);
        // Change reopens the first conflict's actions without changing the text.
        const auto before = fixture.text();
        click(fixture, named("resultChange-", first.section).toUtf8().constData());
        expectShown(fixture,
                    named("resultUseLeft-",
                          test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section)
                              .source.contributionId),
                    true);
        CHECK(fixture.text() == before && fixture.file().conflictCount() == 1);
    });
    scenes.run("resolved bands say Edited after a hand edit and Neither side kept after two Ignores", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller, test_support::choiceFile());
        settlePanes(fixture);
        const auto first = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section);
        const auto second = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section, 1);
        decide(controller, fixture, SourceSide::Stage2, ChoicePreviewFlow::Action::Ignore);
        decide(controller, fixture, SourceSide::Stage3, ChoicePreviewFlow::Action::Ignore);
        CHECK(bandLabel(fixture, first) == QStringLiteral("Neither side kept"));
        decide(controller, fixture, SourceSide::Stage2, ChoicePreviewFlow::Action::ResolveUsingSide, 1);
        CHECK(bandLabel(fixture, second).startsWith(QStringLiteral("Resolved: ")));
        // Typing inside the resolved text makes it manual work.
        const auto at = static_cast<int>(fixture.text().indexOf(QStringLiteral("left later")));
        CHECK(at > 0);
        select(fixture, at + 4, at + 4);
        type(fixture, QStringLiteral("x"));
        settleFor("the Edited band", [&] {
            auto *label = shown(fixture, named("resultResolvedLabel-", second.section));
            return label && label->property("text").toString() == QStringLiteral("Edited");
        });
        CHECK(bandLabel(fixture, first) == QStringLiteral("Neither side kept"));
    });
    scenes.run("a band that moves under its folded row keeps clear of the next row's actions", [] {
        Application controller(test_support::windowConfig());
        // Two marker blocks with no line between them fold to adjacent rows. The first holds
        // two sections, so it stays folded with one of them decided.
        Fixture fixture(controller,
                        test_support::choiceFile("header\nleft one\nshared\nleft two\ncommon\nleft three\ntail\n",
                                                 "header\nright one\nshared\nright two\ncommon\nright three\ntail\n",
                                                 "header\n<<<<<<< ours\nleft one\nshared\nleft two\ncommon\n=======\n"
                                                 "right one\nshared\nright two\ncommon\n>>>>>>> theirs\n<<<<<<< ours\n"
                                                 "left three\n=======\nright three\n>>>>>>> theirs\ntail\n"));
        settlePanes(fixture);
        CHECK(fixture.file().markers().blocks.size() == 2);
        const auto decided = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section);
        const auto openActions = actionNames(fixture, 1) + actionNames(fixture, 2);
        const auto decidedActions = actionNames(fixture, 0);
        decide(controller, fixture, SourceSide::Stage2, ChoicePreviewFlow::Action::ResolveUsingSide);
        CHECK(fixture.file().markers().blocks.size() == 2);
        // With Change open the band does not fit before the first row's actions, so it moves
        // under them, past the second block's row and its actions.
        click(fixture, named("resultChange-", decided.section).toUtf8().constData());
        expectClear(fixture, bandParts(decided.section, decidedActions), openActions);
        // The band does not cover the second block's folded row either.
        const auto band = sceneRect(expectInView(fixture, named("resultResolved-", decided.section)));
        for (auto *row : shownWith(fixture, QStringLiteral("resultConflictRow-")))
            CHECK(!band.intersects(sceneRect(row)));
    });
    scenes.run("a folded row keeps a resolved band and the open conflict's actions apart", [] {
        Application controller(test_support::windowConfig());
        // One marker block holds two sections, so it stays folded until both are decided.
        Fixture fixture(controller, test_support::splitFile());
        settlePanes(fixture);
        const auto decided = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section);
        const auto open = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section, 1);
        CHECK(decided.section != open.section);
        const auto decidedActions = actionNames(fixture, 0), openActions = actionNames(fixture, 1);
        // The folded row has no room for the text of both conflicts' actions, so they show
        // their icons only, and every one is in view.
        for (const auto &name : decidedActions + openActions) {
            auto *button = expectInView(fixture, name);
            CHECK(button->property("display").toInt() == 0);
            CHECK(!button->property("text").toString().isEmpty());
        }
        decide(controller, fixture, SourceSide::Stage2, ChoicePreviewFlow::Action::ResolveUsingSide);
        CHECK(fixture.file().markers().blocks.size() == 1);
        const auto bandName = named("resultResolved-", decided.section);
        const auto actionName = named("resultUseLeft-", open.source.contributionId);
        expectShown(fixture, bandName, true);
        expectShown(fixture, actionName, true);
        auto *band = test_support::waitForLayout(fixture.window, bandName, 60);
        auto *action = test_support::waitForLayout(fixture.window, actionName, 60);
        const auto bandRect = sceneRect(band), actionRect = sceneRect(action);
        // The band sits before the open actions on the folded row or, when the row has no
        // room for it there, on the row under them.
        if (std::abs(bandRect.center().y() - actionRect.center().y()) < bandRect.height())
            CHECK(bandRect.right() < actionRect.left());
        else
            CHECK(bandRect.top() >= actionRect.bottom() - 1
                  && bandRect.top() < actionRect.bottom() + bandRect.height());
        CHECK(test_support::reachable(fixture.window, band) && test_support::reachable(fixture.window, action));
        // All of the band and every open action are in view, and no part of the band covers one.
        expectClear(fixture, bandParts(decided.section), openActions);
        // The band's Change reopens the resolved conflict's actions in the band, and changes
        // no text. With them, the band's label, Change, those actions and Undo are in view
        // and clear of the open conflict's actions.
        const auto before = fixture.text();
        click(fixture, named("resultChange-", decided.section).toUtf8().constData());
        expectShown(fixture, decidedActions.at(1), true);
        expectShown(fixture, actionName, true);
        CHECK(fixture.text() == before);
        expectClear(fixture, bandParts(decided.section, decidedActions), openActions);
        // The open conflict's action decides that conflict alone.
        clickItem(fixture, test_support::waitForLayout(fixture.window, actionName, 60));
        auto *dialog = fixture.object("replacementDialog");
        const auto accepted = [&] {
            const auto &decisions = fixture.file().current().draft.decisions;
            return std::all_of(open.decisions.begin(), open.decisions.end(),
                               [&](const auto &id) { return decisions.at(id).value == DecisionValue::Accepted; });
        };
        settle([&] { return dialog->property("visible").toBool() || accepted(); });
        if (dialog->property("visible").toBool()) {
            CHECK(controller.choices()->choicePreview().value("replacement").toString().contains("left two"));
            CHECK(QMetaObject::invokeMethod(dialog, "accept"));
        }
        fixture.settleCommand();
        settle(accepted);
        for (const auto &id : decided.decisions)
            CHECK(fixture.file().current().draft.decisions.at(id).value == DecisionValue::Accepted);
    });
}

// The source pane's text and the document y of line through its rows.
struct SourcePane {
    QQuickItem *text;
    QObject *blocks;
    qreal yAt(qreal line) const
    {
        qreal y = 0;
        CHECK(QMetaObject::invokeMethod(blocks, "yAtLine", Q_RETURN_ARG(qreal, y), Q_ARG(qreal, line)));
        return y;
    }
    // The scene point at document y in the middle of the text.
    QPoint point(qreal y) const
    {
        return text->mapToScene(QPointF(text->width() / 2, text->property("topPadding").toReal() + y)).toPoint();
    }
};

SourcePane sourcePane(Fixture &fixture, const char *pane)
{
    auto *text = fixture.item((std::string(pane) + "Text").c_str());
    for (auto *parent = text->parentItem(); parent; parent = parent->parentItem())
        if (auto *blocks = parent->property("blocks").value<QObject *>()) return {text, blocks};
    throw std::runtime_error("no rows for the source text");
}

// The context menu of a source range, in its lane.
QObject *rangeMenu(Fixture &fixture, const QString &id)
{
    for (auto *lane : fixture.item("scopedChoices")->childItems())
        for (auto *row : lane->childItems())
            if (auto *menu = row->findChild<QObject *>("choiceMore-" + id, Qt::FindDirectChildrenOnly)) return menu;
    return nullptr;
}

void closeMenu(QObject *menu)
{
    CHECK(QMetaObject::invokeMethod(menu, "close"));
    settle([&] { return !menu->property("visible").toBool(); });
}

// The left side deletes a line the right side has, mid-file or at its end. The
// deletion's rule opens its menu and hovers it; the next line does neither.
void checkDeletionRule(const std::string &left, const std::string &right, bool atEnd)
{
    Application controller(test_support::windowConfig());
    Fixture fixture(controller, test_support::choiceFile(left, right));
    settlePanes(fixture);
    const auto rows = controller.selectedFile()->comparison()->leftRows();
    const auto deletion = std::find_if(rows.begin(), rows.end(), [](const auto &row) { return row.line == row.end; });
    CHECK(deletion != rows.end());
    const auto id = deletion->choice.id;
    const auto pane = sourcePane(fixture, "stage2");
    const auto rule = pane.point(pane.yAt(deletion->line));
    auto *menu = rangeMenu(fixture, id);
    CHECK(menu);
    // Hovering the rule highlights the deletion.
    auto *view = fixture.item("comparisonView");
    const auto hovered = [&] { return view->property("hoverTarget").toMap().value("contributionId").toString(); };
    QTest::mouseMove(fixture.window, rule);
    settleFor("the deletion hovered from its rule", [&] { return hovered() == id; });
    // A right click on the rule opens the deletion's menu.
    QTest::mouseClick(fixture.window, Qt::RightButton, Qt::NoModifier, rule);
    settleFor("the deletion menu opened from its rule", [&] { return menu->property("opened").toBool(); });
    closeMenu(menu);
    if (atEnd) return;
    // The middle of the next line reaches neither.
    const auto next = pane.point(pane.yAt(deletion->line + 0.5));
    QTest::mouseMove(fixture.window, next);
    settleFor("the next line hovered", [&] { return hovered() != id; });
    QTest::mouseClick(fixture.window, Qt::RightButton, Qt::NoModifier, next);
    auto *plain = fixture.object("stage2ContextMenu");
    settleFor("the plain context menu on the next line", [&] { return plain->property("opened").toBool(); });
    CHECK(!menu->property("visible").toBool());
    closeMenu(plain);
}

void addDeletionRuleCases(Group &scenes)
{
    scenes.run("a deletion's rule mid-file opens its menu and hovers it, and the next line does not",
               [] { checkDeletionRule("header\nbridge\ntail\n", "header\nright first\nbridge\ntail\n", false); });
    scenes.run("a deletion's rule at the end of the file opens its menu and hovers it",
               [] { checkDeletionRule("header\ntail\n", "header\ntail\nright last\n", true); });
}
}

void comparison_scene::addResolvedCases(Groups groups)
{
    addResolvedBandCases(groups.scenes);
    addDeletionRuleCases(groups.scenes);
}

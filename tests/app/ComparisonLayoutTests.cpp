// Layout of the comparison window: pane widths, headers, tooltips, the footer, the toolbar and its
// overflow, and the earlier version.
#include "ComparisonCases.h"
#include "ComparisonEditor.h"
#include "ComparisonFolds.h"
#include "ComparisonGeometry.h"
#include "ComparisonRecovery.h"
#include "ComparisonSessionChecks.h"
#include "ComparisonTextProbes.h"
#include "fixtures/AppSession.h"
#include "fixtures/Await.h"
#include "fixtures/ConflictedRepository.h"
#include "fixtures/FileToolbar.h"
#include "fixtures/SyncFaults.h"
#include "fixtures/TextRendering.h"
#include "fixtures/WarningCapture.h"
#include "ui/TextBlocks.h"
#include <QInputMethodEvent>
#include <QQmlComponent>
#include <QScopeGuard>
#include <algorithm>

using test_support::commandResult;
using test_support::visualLines;

using namespace comparison_scene;

namespace {
// The context menu of a source range. A Repeater row can belong to a separate
// QObject tree while it is in the window's visual tree, so search the lanes' rows.
QObject *rangeMenu(Fixture &fixture, const QString &name)
{
    for (auto *lane : fixture.item("scopedChoices")->childItems())
        for (auto *row : lane->childItems())
            if (auto *menu = row->findChild<QObject *>(name, Qt::FindDirectChildrenOnly)) return menu;
    return nullptr;
}

// The objectNames of the source panes' "Use this side" and "Both" buttons that show now:
// visible and revealed by the pointer or by focus, in sorted order.
QStringList revealedSourceActions(Fixture &fixture)
{
    QStringList names;
    const std::function<void(QQuickItem *, qreal)> visit = [&](QQuickItem *item, qreal opacity) {
        if (!item->isVisible()) return;
        opacity *= item->opacity();
        const auto name = item->objectName();
        if (opacity > 0
            && (name.startsWith(QStringLiteral("sourceUseSide-")) || name.startsWith(QStringLiteral("sourceBoth-"))))
            names.append(name);
        for (auto *child : item->childItems()) visit(child, opacity);
    };
    visit(fixture.window->contentItem(), 1);
    names.sort();
    return names;
}

// Rests the pointer on a 1-based line of the left ("stage2") or right ("stage3") source pane
// and waits until the pane's hover observer reports that line, then for two frames, so the
// hover actions have reacted. The actions sit at the pane edge that faces the result and take
// the pointer once they show, so the pointer rests on the other half of the row.
void hoverSourceLine(Fixture &fixture, const std::string &pane, int line)
{
    auto *editor = fixture.item((pane + "Text").c_str());
    const auto *document = editor->property("textDocument").value<QQuickTextDocument *>()->textDocument();
    const auto block = document->findBlockByNumber(line - 1);
    CHECK(block.isValid());
    QQuickItem *sourcePane = editor;
    while (sourcePane && !sourcePane->property("hoveredLine").isValid()) sourcePane = sourcePane->parentItem();
    CHECK(sourcePane);
    auto *viewport = fixture.item((pane + "Viewport").c_str());
    const auto bounds = viewport->mapRectToScene(viewport->boundingRect());
    const auto x = pane == "stage2" ? bounds.left() + bounds.width() / 4 : bounds.right() - bounds.width() / 4;
    QTest::mouseMove(fixture.window, QPointF(x, sceneRectangle(editor, block.position()).center().y()).toPoint());
    settleFor(pane + " line " + std::to_string(line) + " hovered",
              [&] { return sourcePane->property("hoveredLine").toInt() == line; });
    test_support::waitForFrames(fixture.window, "the hover actions react to " + pane + " line " + std::to_string(line));
}

void addNativeLayoutCases(Group &scenes)
{
    scenes.run("unchanged comparison rows retain the source range menu and the focused Result action", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller, test_support::markedFile());
        settlePanes(fixture);
        const auto row = controller.selectedFile()->comparison()->leftRows().first();
        QPointer<QObject> menu = rangeMenu(fixture, "choiceMore-" + row.choice.id);
        CHECK(menu);
        const auto name = ("resultUseLeft-" + row.choice.id).toUtf8();
        QPointer<QQuickItem> control = fixture.item(name.constData());
        control->forceActiveFocus(Qt::TabFocusReason);
        CHECK(test_support::requireAccessible(control, name.constData()));
        controller.selectedFile()->sync();
        controller.selectedFile()->sync();
        CHECK(menu && rangeMenu(fixture, "choiceMore-" + row.choice.id) == menu);
        CHECK(control && fixture.item(name.constData()) == control && control->hasActiveFocus());
        auto *presentation = controller.selectedFile()->comparison();
        const auto stale = presentation->choiceTarget(row.choice.id);
        CHECK(controller.store()->appendFile(namedChoiceFile("other")));
        test_support::awaitRecovery(*controller.store());
        for (const auto *id : {"other", "choices", "other", "choices"}) {
            CHECK(controller.selection()->select(id));
            CHECK(presentation->fileId() == QLatin1String(id) && !presentation->accepts(stale));
            CHECK(!presentation->leftRows().isEmpty() && !presentation->rightRows().isEmpty());
        }
        settlePanes(fixture);
        CHECK(fixture.item("stage2Text")->property("text") == controller.selectedFile()->stage2().value("text"));
    });
    scenes.run("accessibility evidence rejects missing controls and visible text without a name", [] {
        const bool wasActive = QAccessible::isActive();
        QAccessible::setActive(true);
        const auto restore = qScopeGuard([&] { QAccessible::setActive(wasActive); });
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls
            Item {
                Button { objectName: "unnamed"; text: "Visible only"; Accessible.name: "" }
                Button { objectName: "named"; text: "Visible"; Accessible.name: "Accessible control" }
            }
        )",
                          QUrl("accessibility-contract.qml"));
        std::unique_ptr<QObject> root(component.create());
        CHECK(root);
        auto *unnamed = root->findChild<QQuickItem *>("unnamed");
        CHECK(unnamed && unnamed->isVisible() && unnamed->property("text").toString() == "Visible only");
        CHECK(test_support::locatorName(unnamed) == "Visible only");
        CHECK(test_support::accessibleName(unnamed).isEmpty());
        for (auto *control : {static_cast<QQuickItem *>(nullptr), unnamed}) {
            bool rejected = false;
            try {
                test_support::requireAccessible(control, "expected button");
            } catch (const test_support::Failure &) {
                rejected = true;
            }
            CHECK(rejected);
        }
        CHECK(test_support::requireAccessible(root->findChild<QQuickItem *>("named"), "named"));
    });
    scenes.run("QML runtime warnings fail scene readiness without unwinding through a callback", [] {
        QQmlEngine engine;
        QQuickWindow window;
        test_support::failOnQmlWarnings(engine);
        QQmlError warning;
        warning.setUrl(QUrl("intentional-warning-contract.qml"));
        warning.setLine(7);
        warning.setDescription("ReferenceError: intentional contract failure");
        // This intentional diagnostic belongs only to this isolated engine, never the Main scene.
        QTimer::singleShot(0, &engine, [&] { engine.warnings({warning}); });
        bool rejected = false;
        try {
            test_support::waitForStable(&window, "intentional missing geometry",
                                        [] { return static_cast<QQuickItem *>(nullptr); });
        } catch (const test_support::Failure &failure) {
            rejected = std::string(failure.what()).find("intentional-warning-contract.qml:7") != std::string::npos;
        }
        CHECK(rejected && !test_support::failurePending());
    });
    scenes.run("native reading widths, path weights and row insets remain balanced", [] {
        auto sources = *test_support::batchFile().snapshots();
        sources.path = "src/net/retry.cpp";
        const auto launch = sources.launchResult.text.utf8;
        Application controller(test_support::windowConfig());
        Fixture fixture(
            controller,
            FileSession("choices", sources.path, {launch, {}, 0}, {.snapshots = sources, .initializeChoices = true}));
        const auto before = captureWork(fixture, *controller.selectedFile());
        for (const auto height : {720, 800}) {
            fixture.window->resize(1280, height);
            settlePanes(fixture);
            const auto left = fixture.item("stage2Viewport")->width();
            const auto result = fixture.item("resultViewport")->width();
            const auto right = fixture.item("stage3Viewport")->width();
            CHECK(std::max({left, result, right}) - std::min({left, result, right}) <= 1.001);
        }
        const auto directory = fixture.item("selectedPathDirectory")->property("font").value<QFont>();
        const auto basename = fixture.item("selectedPathBasename")->property("font").value<QFont>();
        CHECK(directory.weight() == QFont::Normal);
        CHECK(basename.weight() == QFont::DemiBold);
        auto *list = fixture.item("fileList");
        auto *row = test_support::visualButton(
            list, [](QQuickItem *item) { return item->property("fileId").toString() == QStringLiteral("choices"); });
        CHECK(row);
        const auto plate = row->mapRectToScene(row->boundingRect());
        const auto outer = list->parentItem()->mapRectToScene(list->parentItem()->boundingRect());
        const auto leading = plate.left() - outer.left();
        const auto trailing = outer.right() - plate.right();
        CHECK(leading > 0 && trailing > 0 && std::abs(leading - trailing) < 0.5);
        row->forceActiveFocus(Qt::TabFocusReason);
        CHECK(row->hasActiveFocus() && test_support::reachable(fixture.window, row));
        checkUnchanged(fixture, *controller.selectedFile(), before);
    });
    scenes.run("native identity tooltips render literal text through style wrappers", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        settlePanes(fixture);
        const auto before = captureWork(fixture, *controller.selectedFile());
        const auto literal = QStringLiteral("<b>literal identity & source</b>");
        for (const auto *side : {"stage2", "stage3"}) {
            const auto identityName = QString::fromLatin1(side) + QStringLiteral("Identity");
            auto *identity = fixture.item(identityName.toUtf8().constData());
            auto *tooltip = identity->findChild<QObject *>(identityName + QStringLiteral("ToolTip"));
            CHECK(tooltip && tooltip->setProperty("literalText", literal));
            CHECK(QMetaObject::invokeMethod(tooltip, "open"));
            settleFor("identity tooltip opened", [&] { return tooltip->property("opened").toBool(); });
            int labels = 0;
            const std::function<void(QQuickItem *)> visit = [&](QQuickItem *item) {
                if (item->property("textFormat").isValid() && item->property("text").toString() == literal) {
                    ++labels;
                    CHECK(item->property("textFormat").toInt() == Qt::PlainText);
                }
                for (auto *child : item->childItems()) visit(child);
            };
            auto *content = tooltip->property("contentItem").value<QQuickItem *>();
            CHECK(content);
            visit(content);
            CHECK(labels > 0);
            CHECK(QMetaObject::invokeMethod(tooltip, "close"));
            settleFor("identity tooltip closed", [&] { return !tooltip->property("visible").toBool(); });
        }
        checkUnchanged(fixture, *controller.selectedFile(), before);
    });
}

void addSourceChoiceLayoutCases(Group &scenes)
{
    scenes.run("source panes reserve no column, hover shows no line buttons, and the text opens range menus", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        settlePanes(fixture);
        const auto before = captureWork(fixture, *controller.selectedFile());
        auto *comparison = fixture.item("comparisonView");
        for (const auto *side : {"stage2", "stage3"}) {
            const auto prefix = std::string(side);
            auto *viewport = fixture.item((prefix + "Viewport").c_str());
            CHECK(std::abs(viewport->x()) < 0.01);
            CHECK(std::abs(viewport->width() - viewport->parentItem()->width()) < 0.01);
            CHECK(fixture.item((prefix + "Backgrounds").c_str())->width() >= viewport->width());
            auto *gutter = fixture.item((prefix + "Gutter").c_str());
            CHECK(std::abs(gutter->mapToScene(QPointF()).x() - viewport->mapToScene(QPointF()).x()) < 0.01);
            CHECK(!test_support::visualItem(fixture.window->contentItem(),
                                            QString::fromStdString(prefix + "ChoiceColumn")));
            const auto width = viewport->width();
            CHECK(comparison->setProperty("showChoices", false));
            CHECK(std::abs(viewport->width() - width) < 0.01);
            CHECK(comparison->setProperty("showChoices", true));
        }
        const auto &section = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section);
        const auto &line = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Line);
        CHECK(line.section == section.section);
        const auto id = QString::fromStdString(section.source.contributionId);
        const auto &contributions = controller.selectedFile()->comparison()->contributions();
        const auto range = std::find_if(contributions.cbegin(), contributions.cend(),
                                        [&](const auto &contribution) { return contribution.id == id; });
        CHECK(range != contributions.cend());
        // Hovering a range highlights it and shows its conflict's "Use this side" and "Both".
        // Line Accept and Ignore stay in the context menu: no button shows them.
        auto *editor = fixture.item("stage2Text");
        QTest::mouseMove(fixture.window, sceneRectangle(editor, range->sourceUtf16Begin).center().toPoint());
        settle(
            [&] { return revealedSourceActions(fixture) == QStringList{"sourceBoth-" + id, "sourceUseSide-" + id}; });
        int sourceButtons = 0;
        const std::function<void(QQuickItem *)> visit = [&](QQuickItem *item) {
            const auto name = item->objectName();
            sourceButtons += name.startsWith(QStringLiteral("choiceAccept-"))
                || name.startsWith(QStringLiteral("choiceIgnore-")) || name.startsWith(QStringLiteral("choiceMenu-"));
            for (auto *child : item->childItems()) visit(child);
        };
        visit(fixture.window->contentItem());
        CHECK_EQ(sourceButtons, 0);
        // The keyboard menu gesture on the range's line opens its menu: the line's Accept and
        // Ignore, then the conflict's actions.
        auto *menu = rangeMenu(fixture, QStringLiteral("choiceMore-") + id);
        CHECK(menu);
        test_support::sourceLineMenu(fixture.window, editor, fixture.item("stage2Viewport"), range->sourceLineBegin,
                                     Qt::Key_Menu);
        settleFor("the source range menu opened", [&] { return menu->property("visible").toBool(); });
        const auto lineId = QString::fromStdString(line.source.contributionId);
        for (const auto &entry : {QStringLiteral("choiceAccept-") + lineId, QStringLiteral("choiceIgnore-") + lineId,
                                  QStringLiteral("choiceUseLeft-") + id, QStringLiteral("choiceBothLeftFirst-") + id,
                                  QStringLiteral("choiceBothRightFirst-") + id, QStringLiteral("choiceEdit-") + id})
            CHECK(test_support::waitForLayout(fixture.window, entry, 60));
        QTest::keyClick(fixture.window, Qt::Key_Escape);
        settleFor("the source range menu closed", [&] { return !menu->property("visible").toBool(); });
        checkUnchanged(fixture, *controller.selectedFile(), before);
    });
    scenes.run("hovering a side-pane conflict offers Use this side and Both through the choice preview", [] {
        // Git writes the block on result lines 4-13 and merges "title" above it cleanly.
        // The conflict is left lines 3-4 and right lines 4-5.
        const QString launch = "title\ntitle\n\n<<<<<<< ours\nintro edited\n\n||||||| base\nintro\n\n=======\nadded\n"
                               "intro\n>>>>>>> theirs\nnext\n";
        Application controller(test_support::windowConfig());
        Fixture fixture(controller,
                        test_support::diff3File("title\n\nintro edited\n\nnext\n",
                                                "title\ntitle\n\nadded\nintro\nnext\n", "title\n\nintro\n\nnext\n",
                                                test_support::ConflictStyle::Diff3));
        settlePanes(fixture);
        CHECK(fixture.text() == launch && fixture.file().conflictCount() == 1);
        const auto section = fixture.file().markerSections().front().sections.front();
        const auto scope = [&](SourceSide side) {
            return QString::fromStdString(fixture.file().catalogue().section(section, side)->source.contributionId);
        };
        const auto left = scope(SourceSide::Stage2);
        const auto right = scope(SourceSide::Stage3);
        const QStringList leftActions{"sourceBoth-" + left, "sourceUseSide-" + left};
        const QStringList rightActions{"sourceBoth-" + right, "sourceUseSide-" + right};
        const auto button = [&](const QString &name) { return fixture.item(name.toUtf8().constData()); };
        const auto expectActions = [&](const QStringList &names) {
            for (const auto &name : names) {
                auto *action = button(name);
                CHECK(action->isEnabled() && action->activeFocusOnTab());
                CHECK(!test_support::accessibleName(action).isEmpty());
                CHECK(!qmlValue(action, QStringLiteral("ToolTip.text")).toString().isEmpty());
            }
            CHECK(button(names.at(1))->property("text").toString() == "Use this side");
            CHECK(button(names.at(0))->property("text").toString() == "Both");
        };
        // A clean range shows nothing; any line of the pink range shows the conflict's actions.
        hoverSourceLine(fixture, "stage2", 1);
        CHECK(revealedSourceActions(fixture).isEmpty());
        hoverSourceLine(fixture, "stage2", 3);
        CHECK_EQ(revealedSourceActions(fixture), leftActions);
        expectActions(leftActions);
        hoverSourceLine(fixture, "stage2", 4);
        CHECK_EQ(revealedSourceActions(fixture), leftActions);
        // Use this side goes through the choice preview and resolves the conflict with the left side.
        test_support::hoverAndClickItem(fixture.window, button("sourceUseSide-" + left));
        auto *dialog = fixture.object("replacementDialog");
        settleFor("the left side previewed or applied",
                  [&] { return dialog->property("visible").toBool() || fixture.file().conflictCount() == 0; });
        if (dialog->property("visible").toBool()) CHECK(QMetaObject::invokeMethod(dialog, "confirm"));
        fixture.settleCommand();
        settleFor("the left side applied", [&] { return fixture.text() == "title\ntitle\n\nintro edited\n\nnext\n"; });
        CHECK(fixture.file().conflictCount() == 0);
        // A resolved conflict shows nothing in either pane.
        hoverSourceLine(fixture, "stage2", 1);
        hoverSourceLine(fixture, "stage2", 3);
        CHECK(revealedSourceActions(fixture).isEmpty());
        hoverSourceLine(fixture, "stage3", 4);
        CHECK(revealedSourceActions(fixture).isEmpty());
        key(fixture, Qt::Key_Z, Qt::ControlModifier);
        settleFor("the choice undone", [&] { return fixture.text() == launch && fixture.file().conflictCount() == 1; });
        hoverSourceLine(fixture, "stage3", 4);
        CHECK_EQ(revealedSourceActions(fixture), rightActions);
        expectActions(rightActions);
        // Focus reveals the actions without the pointer, so the Tab path reaches them.
        hoverSourceLine(fixture, "stage3", 1);
        CHECK(revealedSourceActions(fixture).isEmpty());
        button("sourceUseSide-" + right)->forceActiveFocus(Qt::TabFocusReason);
        settleFor("the focused actions shown", [&] { return revealedSourceActions(fixture) == rightActions; });
        // Both in the right pane previews the chosen order, and accepting it resolves the conflict.
        test_support::hoverAndClickItem(fixture.window, button("sourceBoth-" + right));
        clickItem(fixture, test_support::waitForLayout(fixture.window, "sourceBothLeftFirst-" + right, 60));
        settleFor("the Both preview opened", [&] { return dialog->property("visible").toBool(); });
        const auto replacement = controller.choices()->choicePreview().value("replacement").toString();
        CHECK(replacement.indexOf("intro edited") >= 0
              && replacement.indexOf("intro edited") < replacement.indexOf("added"));
        CHECK(QMetaObject::invokeMethod(dialog, "confirm"));
        fixture.settleCommand();
        settleFor("both sides applied, left first",
                  [&] { return fixture.text() == "title\ntitle\n\nintro edited\n\nadded\nintro\nnext\n"; });
        CHECK(fixture.file().conflictCount() == 0);
    });
    scenes.run("a long conflict scrolled past its first row shows its hover actions on its first row in view", [] {
        // The left side replaces one line with 60, so its conflict is left lines 2-61: more
        // rows than the pane shows.
        std::string lines;
        for (int line = 1; line <= 60; ++line) lines += "left " + std::to_string(line) + "\n";
        const auto left = "head\n" + lines + "tail\n";
        Application controller(test_support::windowConfig());
        Fixture fixture(controller,
                        test_support::diff3File(left, "head\nright\ntail\n", "head\nold\ntail\n",
                                                test_support::ConflictStyle::Diff3));
        settlePanes(fixture);
        CHECK(fixture.file().conflictCount() == 1);
        const auto section = fixture.file().markerSections().front().sections.front();
        const auto id = QString::fromStdString(
            fixture.file().catalogue().section(section, SourceSide::Stage2)->source.contributionId);
        const QStringList actions{"sourceBoth-" + id, "sourceUseSide-" + id};
        auto *gutter = fixture.item("stage2Gutter");
        auto *viewport = fixture.item("stage2Viewport");
        // The top or the first row's height of a line's gutter row, in the pane's content.
        const auto row = [&](int line, const char *field) {
            return qmlValue(
                       gutter,
                       QStringLiteral("rows.find(row => row.number === %1).%2").arg(line).arg(QLatin1String(field)))
                .toReal();
        };
        // The top of the viewport cuts line 12 in half, so line 13 is the conflict's first row
        // wholly in view, and its first row, line 2, is far above.
        CHECK(viewport->setProperty("contentY", row(12, "top") + row(12, "height") / 2));
        settleFor("the conflict's first row scrolled out of view",
                  [&] { return gutter->mapToScene(QPointF(0, row(3, "top"))).y() < sceneBounds(viewport).top(); });
        // Hovering any of its pink lines in view shows the actions on line 13, at the same
        // place for each line, so the pointer can reach them.
        const auto button = [&](const QString &name) { return fixture.item(name.toUtf8().constData()); };
        for (const int hovered : {21, 24}) {
            hoverSourceLine(fixture, "stage2", hovered);
            CHECK_EQ(revealedSourceActions(fixture), actions);
            for (const auto &name : actions) {
                auto *action = button(name);
                CHECK(action->isEnabled());
                const auto bounds = sceneBounds(action);
                CHECK_LT(std::abs(bounds.top() - gutter->mapToScene(QPointF(0, row(13, "top"))).y()), 0.5);
                CHECK(bounds.top() >= sceneBounds(viewport).top() && bounds.bottom() <= sceneBounds(viewport).bottom());
            }
        }
        // Use this side goes through the choice preview and resolves the conflict with the left side.
        test_support::hoverAndClickItem(fixture.window, button("sourceUseSide-" + id));
        auto *dialog = fixture.object("replacementDialog");
        settleFor("the left side previewed or applied",
                  [&] { return dialog->property("visible").toBool() || fixture.file().conflictCount() == 0; });
        if (dialog->property("visible").toBool()) CHECK(QMetaObject::invokeMethod(dialog, "confirm"));
        fixture.settleCommand();
        settleFor("the left side applied", [&] { return fixture.text() == QString::fromStdString(left); });
        CHECK(fixture.file().conflictCount() == 0);
    });
    scenes.run("pane headers do not rearrange recursively", [] {
        const test_support::WarningCapture rearranges(
            [](const QString &message) { return message.contains(QStringLiteral("Detected recursive rearrange")); });
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        fixture.window->resize(960, 540);
        settle([&] { return fixture.item("stage2Label")->width() > 0; });
        fixture.window->resize(1500, 1100);
        test_support::waitForFrames(fixture.window, "the resized headers are laid out");
        CHECK_EQ(rearranges.count(), 0);
    });
}

void clickWholeFileDialog(Fixture &fixture, const QString &label)
{
    auto *dialog = fixture.object("wholeFileDialog");
    settleFor("the whole-file dialog opened", [&] { return dialog->property("opened").toBool(); });
    auto *root = test_support::popupRoot(dialog);
    auto *button = test_support::waitForStable(
        fixture.window, label.toStdString(), [&] { return test_support::namedButton(root, label); }, 60);
    clickItem(fixture, button);
    settleFor("the whole-file dialog closed", [&] { return !dialog->property("visible").toBool(); });
    fixture.settleCommand();
}

// Whether the Source choices menu offers a whole-file entry, read from the entry's action
// so the check leaves the menu closed.
bool wholeFileEntryEnabled(Fixture &fixture, const char *entry)
{
    return qmlValue(fixture.item("fileToolBar"),
                    QStringLiteral("(function () { const entries = fileChoices.entries;"
                                   " for (let i = 0; i < entries.length; ++i)"
                                   " if (entries[i].controlName === '%1') return entries[i].enabled;"
                                   " throw new Error('missing Source choices entry %1'); })()")
                        .arg(QLatin1String(entry)))
        .toBool();
}

void addWholeFileCases(Group &scenes)
{
    scenes.run("the Source choices menu previews the entire captured file from either side", [] {
        test_support::ConflictedRepository repo;
        const auto bridge = QByteArray::fromStdString(numberedLines("bridge", 1, 8));
        const auto suffix = QByteArray::fromStdString(numberedLines("suffix", 1, 8));
        repo.commit({{"choices.txt", "header\nbase first\n" + bridge + "base later\n" + suffix + "tail\n"},
                     {"other.txt", "other base\n"}},
                    "base");
        repo.conflict({{"choices.txt", "header\nleft first\n" + bridge + "left later\n" + suffix + "left tail\n"},
                       {"other.txt", "other left\n"}},
                      {{"choices.txt", "header\nright first\n" + bridge + "right later\n" + suffix + "tail\n"},
                       {"other.txt", "other right\n"}});
        const auto unmerged = repo.git({"ls-files", "--unmerged", "-z"});
        CHECK(repo.unmerged("choices.txt") && repo.unmerged("other.txt"));
        const auto worktree = test_support::readFile(repo.path("choices.txt"));
        const auto otherWorktree = test_support::readFile(repo.path("other.txt"));
        auto config = test_support::windowConfig(test_support::gitExecutable());
        config.git.environment = git::GitEnvironment::from(repo.environment);
        Application controller(std::move(config));
        const auto fileId = QString::fromStdString(test_support::fileIdOf("choices.txt"));
        test_support::openRepository(controller, repo.root, fileId);
        Fixture fixture(controller, fileId);
        settlePanes(fixture);
        const auto other = test_support::loadedFile(controller, "other.txt").current();
        const auto checkIsolation = [&] {
            const auto otherNow = test_support::loadedFile(controller, "other.txt").current();
            CHECK(otherNow.id == other.id && otherNow.draft == other.draft);
            CHECK(test_support::readFile(repo.path("choices.txt")) == worktree);
            CHECK(test_support::readFile(repo.path("other.txt")) == otherWorktree);
            CHECK(repo.git({"ls-files", "--unmerged", "-z"}) == unmerged);
        };
        const auto entry = [](const char *side) {
            return QLatin1String(side) == "stage2" ? "wholeFileLeft" : "wholeFileRight";
        };
        const auto enabled = [&](bool left, bool right) {
            return wholeFileEntryEnabled(fixture, entry("stage2")) == left
                && wholeFileEntryEnabled(fixture, entry("stage3")) == right;
        };
        const auto cursorAt = [&](const char *text) {
            const auto at = static_cast<int>(fixture.text().indexOf(QString::fromLatin1(text)));
            CHECK(at >= 0);
            select(fixture, at, at);
        };
        auto *comparison = controller.selectedFile()->comparison();
        // The two conflicts in result order. The separate tail change also has a contribution.
        QStringList sections;
        for (const auto &block : comparison->markerBlocks()) {
            const auto blockSections = block.toMap().value("sections").toStringList();
            CHECK(blockSections.size() == 1);
            sections.push_back(blockSections.front());
        }
        CHECK(sections.size() == 2);
        const auto state = [&](const QString &section, const char *side) {
            for (const auto &region : comparison->contributions()) {
                if (region.section == section && region.scope == "section" && region.side == QLatin1String(side))
                    return region.state;
            }
            return QString();
        };
        const auto decided = [&](const QString &section, const char *accepted, const char *ignored) {
            return state(section, accepted) == "accepted" && state(section, ignored) == "ignored";
        };
        CHECK(fixture.file().snapshots()->stage2 && fixture.file().snapshots()->stage3);
        const auto left = QString::fromStdString(fixture.file().snapshots()->stage2->worktree.utf8);
        const auto right = QString::fromStdString(fixture.file().snapshots()->stage3->worktree.utf8);
        CHECK(left.contains("left tail") && right.endsWith("\ntail\n"));
        auto *dialog = fixture.object("wholeFileDialog");
        const auto openPreview = [&](const char *side, const char *label, const QString &before, const QString &after) {
            clickMenuEntry(fixture, "sourceChoicesMenu", entry(side));
            fixture.settleCommand();
            CHECK(dialog->property("visible").toBool());
            const auto preview = controller.choices()->wholeFilePreview();
            CHECK(preview.value("path").toString() == "choices.txt" && preview.value("side").toString() == label);
            CHECK(fixture.item("wholeFileBeforeText")->property("text").toString() == before);
            CHECK(fixture.item("wholeFileAfterText")->property("text").toString() == after);
            CHECK(fixture.text() == before);
        };
        const auto launch = fixture.file().current();
        select(fixture, 0, 0);
        type(fixture, QStringLiteral("manual "));
        settleFor("the manual edit is recorded", [&] { return fixture.file().current().id != launch.id; });
        fixture.settleCommand();
        const auto manual = fixture.file().current();
        const auto manualText = QString::fromStdString(manual.draft.text);
        CHECK(manualText.startsWith("manual header\n"));
        cursorAt("left later");
        settleFor("both sides are available", [&] { return enabled(true, true); });
        openPreview("stage2", "Left", manualText, left);
        clickWholeFileDialog(fixture, "Cancel");
        CHECK(fixture.file().current().id == manual.id && fixture.file().current().draft == manual.draft);
        CHECK(fixture.text() == manualText);
        checkIsolation();
        auto *editor = fixture.item("resultText");
        editor->forceActiveFocus();
        QInputMethodEvent preedit(QString::fromUtf8("か"), {});
        QCoreApplication::sendEvent(editor, &preedit);
        CHECK(editor->property("inputMethodComposing").toBool() && enabled(false, false));
        QInputMethodEvent endPreedit;
        QCoreApplication::sendEvent(editor, &endPreedit);
        settleFor("composition ended", [&] { return enabled(true, true); });
        openPreview("stage2", "Left", manualText, left);
        clickWholeFileDialog(fixture, "Replace whole file");
        const auto afterLeft = fixture.file().current();
        CHECK(fixture.text() == left && QString::fromStdString(afterLeft.draft.text) == left);
        for (const auto &section : sections) CHECK(decided(section, "stage2", "stage3"));
        CHECK(comparison->markerBlocks().isEmpty());
        checkIsolation();

        settleFor("both entries remain enabled after all conflicts are decided", [&] { return enabled(true, true); });
        openPreview("stage3", "Right", left, right);
        clickWholeFileDialog(fixture, "Replace whole file");
        const auto afterRight = fixture.file().current();
        CHECK(fixture.text() == right && QString::fromStdString(afterRight.draft.text) == right);
        for (const auto &section : sections) CHECK(decided(section, "stage3", "stage2"));
        key(fixture, Qt::Key_Z, Qt::ControlModifier);
        CHECK(fixture.text() == left && fixture.file().current().draft == afterLeft.draft);
        key(fixture, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        CHECK(fixture.text() == right && fixture.file().current().draft == afterRight.draft);
        checkIsolation();
        key(fixture, Qt::Key_Z, Qt::ControlModifier);
        key(fixture, Qt::Key_Z, Qt::ControlModifier);
        CHECK(fixture.text() == manualText && fixture.file().current().draft == manual.draft);

        // Resolve just the second conflict with Use left from its source range menu.
        const auto &contributions = comparison->contributions();
        const auto range = std::find_if(contributions.cbegin(), contributions.cend(), [&](const auto &region) {
            return region.section == sections[1] && region.side == "stage2" && region.scope == "section";
        });
        CHECK(range != contributions.cend());
        const auto entryName = QStringLiteral("choiceUseLeft-") + range->id;
        test_support::sourceLineMenu(fixture.window, fixture.item("stage2Text"), fixture.item("stage2Viewport"),
                                     range->sourceLineBegin);
        clickItem(fixture, test_support::waitForLayout(fixture.window, entryName, 60));
        fixture.settleCommand();
        CHECK(decided(sections[1], "stage2", "stage3"));
        CHECK(state(sections[0], "stage2") == "undecided" && state(sections[0], "stage3") == "undecided");
        CHECK(comparison->markerBlocks().size() == 1);
        const auto bridgeText = QString::fromUtf8(bridge);
        const auto prefixEnd = manualText.indexOf(bridgeText) + bridgeText.size();
        CHECK(fixture.text()
              == manualText.left(prefixEnd) + "left later\n" + QString::fromUtf8(suffix) + "left tail\n");
        CHECK(!dialog->property("visible").toBool());
        checkIsolation();
    });
    scenes.run("whole-file entries distinguish an empty capture from an unavailable source", [] {
        auto captured = *test_support::choiceFile("", "right\n", "draft\n").snapshots();
        captured.stage3.reset();
        Application controller(test_support::windowConfig());
        Fixture fixture(controller,
                        FileSession("choices", captured.path, {captured.launchResult.text.utf8, {}, 0},
                                    {.snapshots = captured, .initializeChoices = true}));
        settlePanes(fixture);
        CHECK(controller.selectedFile()->canEdit());
        CHECK(fixture.item("stage2Text")->property("text").toString().isEmpty());
        CHECK(fixture.item("stage3Text")->property("text").toString().isEmpty());
        CHECK(wholeFileEntryEnabled(fixture, "wholeFileLeft"));
        CHECK(!wholeFileEntryEnabled(fixture, "wholeFileRight"));
        clickMenuEntry(fixture, "sourceChoicesMenu", "wholeFileLeft");
        fixture.settleCommand();
        CHECK(fixture.object("wholeFileDialog")->property("visible").toBool());
        CHECK(fixture.item("wholeFileBeforeText")->property("text").toString() == "draft\n");
        CHECK(fixture.item("wholeFileAfterText")->property("text").toString().isEmpty());
        CHECK(fixture.text() == "draft\n");
        clickWholeFileDialog(fixture, "Replace whole file");
        CHECK(fixture.text().isEmpty() && fixture.file().current().draft.text.empty());
    });
}

void addReadingStateLayoutCases(Group &scenes)
{
    scenes.run("pane budget uses the laid-out editor row", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller, test_support::choiceFile("left\n", "right\n", "result\n"));
        auto *editor = fixture.item("resultText");
        auto *document = editor->property("textDocument").value<QQuickTextDocument *>();
        CHECK(document && document->textDocument());
        auto *text = document->textDocument();
        settle([&] {
            return text->begin().blockFormat().lineHeightType() == QTextBlockFormat::LineDistanceHeight
                && text->lastBlock().blockFormat().lineHeightType() == QTextBlockFormat::LineDistanceHeight;
        });
        const auto first = sceneRectangle(editor, text->begin().position());
        const auto second = sceneRectangle(editor, text->begin().next().position());
        const auto row = second.y() - first.y();
        const auto budgetRow = fixture.item("comparisonView")->property("rowHeight").toReal();
        CHECK(row > 0 && std::abs(budgetRow - std::ceil(row)) < 0.01);
        const auto *blocks = fixture.item("resultGutter")->property("blocks").value<branch_truce::TextBlocks *>();
        CHECK(blocks && std::abs(budgetRow - std::ceil(blocks->rowHeight())) < 0.01);
        CHECK(!controller.selectedFile()->mimeIcon().isEmpty());
        CHECK(!fixture.item("selectedTypeIcon")->property("source").toString().isEmpty());
    });
    scenes.run("spaced rows preserve work through wrapping, typing and history", [] {
        const std::string longLine(600, 'x');
        const std::string original = longLine + "\nsecond\n";
        Application controller(test_support::windowConfig());
        Fixture fixture(controller, test_support::diff3File(original, original, original, original));
        settlePanes(fixture);
        const auto before = captureWork(fixture, *controller.selectedFile());
        CHECK(fixture.item("showEarlier")->setProperty("checked", true));
        CHECK(fixture.item("wrapLines")->setProperty("checked", true));
        const auto expected = fixture.item("comparisonView")->property("rowHeight").toReal();
        for (const auto *name : {"stage2Text", "resultText", "stage3Text", "earlierText"}) {
            auto *editor = fixture.item(name);
            auto *doc = editor->property("textDocument").value<QQuickTextDocument *>()->textDocument();
            settle([&] { return visualLines(editor, 0) > 1; });
            const auto first = doc->begin();
            auto *layout = first.layout();
            for (int row = 1; row < layout->lineCount(); ++row) {
                const auto a = sceneRectangle(editor, first.position() + layout->lineAt(row - 1).textStart());
                const auto b = sceneRectangle(editor, first.position() + layout->lineAt(row).textStart());
                CHECK(std::abs((b.y() - a.y()) - expected) < 0.01);
            }
            const auto last =
                sceneRectangle(editor, first.position() + layout->lineAt(layout->lineCount() - 1).textStart());
            const auto next = sceneRectangle(editor, first.next().position());
            CHECK(std::abs(next.y() - last.y() - expected) < 0.01);
            CHECK(expected > last.height());
            CHECK(!doc->isUndoRedoEnabled() && doc->availableUndoSteps() == 0);
        }
        checkUnchanged(fixture, *controller.selectedFile(), before);
        checkRecovered(*controller.store(), *controller.files(), before.draft);
        select(fixture, 0, 0);
        key(fixture, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
        key(fixture, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
        const auto edited = captureWork(fixture, *controller.selectedFile());
        CHECK(edited.draft.text == "a\n" + original);
        CHECK(edited.draft.decisions == before.draft.decisions);
        checkRecovered(*controller.store(), *controller.files(), edited.draft);
        CHECK(commandResult(controller,
                            controller.commands()->undo("choices", QString::number(fixture.file().current().id))));
        CHECK(fixture.file().current().draft.text == "a" + original);
        CHECK(commandResult(controller,
                            controller.commands()->undo("choices", QString::number(fixture.file().current().id))));
        CHECK(fixture.file().current().draft == before.draft);
        CHECK(commandResult(controller,
                            controller.commands()->redo("choices", QString::number(fixture.file().current().id))));
        CHECK(commandResult(controller,
                            controller.commands()->redo("choices", QString::number(fixture.file().current().id))));
        CHECK(fixture.file().current().draft == edited.draft);
        settle([&] { return visualLines(fixture.item("resultText"), 1) > 1; });
        auto &document = resultDocument(fixture);
        settle([&] {
            for (auto block = document.begin(); block.isValid(); block = block.next())
                if (block.blockFormat().lineHeightType() != QTextBlockFormat::LineDistanceHeight) return false;
            return true;
        });
        for (auto block = document.begin(); block.isValid(); block = block.next())
            CHECK(block.blockFormat().lineHeightType() == QTextBlockFormat::LineDistanceHeight);
        CHECK(document.availableUndoSteps() == 0);
        checkRecovered(*controller.store(), *controller.files(), edited.draft);
    });
    scenes.run("recovery failures stay visible on unselected file rows", [] {
        const auto faults = std::make_shared<test_support::SyncFaults>();
        auto config = test_support::windowConfig();
        config.files = faults;
        Application controller(std::move(config));
        Fixture fixture(controller);
        CHECK(controller.store()->appendFile(namedChoiceFile("other")));
        // The one-shot fault must reach the edit, after both initial captures are durable.
        test_support::awaitRecovery(*controller.store());
        CHECK(!controller.files()->hasPendingRecovery());
        const auto original = fixture.text();
        select(fixture, 0, 0);
        {
            const test_support::ArmedFault fault(*faults, test_support::SyncFaults::Point::JournalSync);
            key(fixture, Qt::Key_A, Qt::NoModifier, "a");
            // Typing is recorded behind the editor, once the burst ends.
            settle([&] { return controller.files()->hasPendingRecovery(); });
            CHECK_EQ(faults->failures.load(), 1);
        }
        settle([&] { return controller.files()->hasPendingRecovery(); });
        CHECK(!controller.store()->pendingAction("other"));
        CHECK(controller.store()->pendingAction("choices") == SessionStore::Action::ReplaceDraft);
        const std::function<QQuickItem *(QQuickItem *)> rowFor = [&](QQuickItem *item) -> QQuickItem * {
            if (item->property("fileId").toString() == QStringLiteral("choices")
                && item->property("subtitle").isValid())
                return item;
            for (auto *child : item->childItems())
                if (auto *found = rowFor(child)) return found;
            return nullptr;
        };
        auto *row = rowFor(fixture.item("fileList"));
        CHECK(row);
        const auto failure = controller.selectedFile()->status();
        CHECK(failure.contains(QStringLiteral("Recovery failed")));
        settle([&] { return row->property("subtitle").toString() == failure; });
        CHECK(controller.selection()->select("other"));
        CHECK(row->property("subtitle").toString() == failure);
        CHECK(!controller.editor()->editable());
        CHECK(!wholeFileEntryEnabled(fixture, "wholeFileLeft") && !wholeFileEntryEnabled(fixture, "wholeFileRight"));
        CHECK(controller.selection()->select("choices"));
        test_support::waitForLayout(fixture.window, QStringLiteral("retryRecovery"), 60);
        click(fixture, "retryRecovery");
        settle([&] { return !controller.files()->hasPendingRecovery(); });
        CHECK(row->property("subtitle").toString() != failure);
        CHECK(fixture.text() == QStringLiteral("a") + original);
        checkRecovered(*controller.store(), *controller.files(), fixture.file().current().draft, 2);
    });
    scenes.run("the footer projects captured text format without editing the buffer", [] {
        auto sources = *test_support::choiceFile().snapshots();
        sources.launchResult.text.format.encoding = SnapshotFormat::Encoding::Utf16LittleEndian;
        sources.launchResult.text.format.newline = SnapshotFormat::Newline::CrLf;
        sources.launchResult.text.format.bom = true;
        const auto encoded = storage::serializeText(
            QByteArray::fromStdString(sources.launchResult.text.utf8),
            {SnapshotFormat::Encoding::Utf16LittleEndian, true, SnapshotFormat::Newline::CrLf, true});
        CHECK(encoded.document);
        sources.launchResult.text.bytes = encoded.document->originalBytes.toStdString();
        sources.launchResult.identity.size = encoded.document->originalBytes.size();
        Application controller(test_support::windowConfig());
        Fixture fixture(controller,
                        FileSession("choices", "choices.txt", {sources.launchResult.text.utf8, {}, 0},
                                    {.snapshots = sources, .initializeChoices = true}));
        const auto before = captureWork(fixture, *controller.selectedFile());
        CHECK(controller.selectedFile()->formatDescription() == QStringLiteral("UTF-16 LE with BOM · CRLF"));
        CHECK(fixture.item("fileFacts")
                  ->property("text")
                  .toString()
                  .contains(QStringLiteral("UTF-16 LE with BOM · CRLF")));
        checkUnchanged(fixture, *controller.selectedFile(), before);
    });
    scenes.run("header operation and footer progress stay separate", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        auto *subtitle = fixture.item("repositorySubtitle");
        CHECK(subtitle->property("text").toString() == controller.loader()->operationDescription());
        CHECK(fixture.item("workflowStatus")->property("text").toString() == QStringLiteral("0 of 1 file resolved"));
        CHECK(controller.store()->appendFile(FileSession(
            "outside", "diagram.png", {}, {.support = Support::OutsideApp, .supportDetail = "image content"})));
        settle([&] {
            return fixture.item("workflowStatus")->property("text").toString()
                == QStringLiteral("0 of 2 files resolved");
        });
        CHECK(subtitle->property("text").toString() == controller.loader()->operationDescription());
    });
}

void addComparisonLayoutCases(Group &scenes)
{
    scenes.run("actual comparison keeps verified sources around the editable launch result", [] {
        const std::string launch = "manual launch UTF-8 \xc3\xa9 \xf0\x9f\x98\x80\n";
        Application controller(test_support::windowConfig());
        Fixture fixture(controller, test_support::choiceFile("left capture\n", "right capture\n", launch));
        const auto before = fixture.file().current();
        CHECK(fixture.text().toStdString() == launch);
        for (const auto side : {SourceSide::Stage2, SourceSide::Stage3}) {
            const auto *prefix = side == SourceSide::Stage2 ? "stage2" : "stage3";
            const auto &source =
                side == SourceSide::Stage2 ? fixture.file().snapshots()->stage2 : fixture.file().snapshots()->stage3;
            CHECK(fixture.item((std::string(prefix) + "Text").c_str())->property("readOnly").toBool());
            CHECK(fixture.item((std::string(prefix) + "Text").c_str())->property("text").toString().toStdString()
                  == source->worktree.utf8);
            const auto label = fixture.item((std::string(prefix) + "Label").c_str())->property("text").toString();
            CHECK(label.contains(QString::fromStdString(source->label)));
            const auto identity = fixture.item((std::string(prefix) + "Identity").c_str())->property("text").toString();
            CHECK(identity == QString::fromStdString(*source->commitId).left(10));
            const auto projected = controller.selectedFile()->property(prefix).toMap();
            CHECK(projected.value("commitId").toString().toStdString() == *source->commitId);
        }
        CHECK(!fixture.item("resultText")->property("readOnly").toBool());
        CHECK(fixture.item("resultLabel")->property("text").toString() == QStringLiteral("Result"));
        const auto x = [&](const char *name) { return fixture.item(name)->mapToScene({0, 0}).x(); };
        CHECK(x("stage2Text") < x("resultText") && x("resultText") < x("stage3Text"));
        CHECK(fixture.file().current().id == before.id && fixture.file().current().draft == before.draft);
        checkRecovered(*controller.store(), *controller.files(), before.draft);
    });
    scenes.run("toolbar commands report a button role and only the toggles are checkable", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        // One line per control, so a failure names every control that reports the wrong role.
        const auto describe = [&](const char *name) {
            auto *item = fixture.item(name);
            auto *iface = QAccessible::queryAccessibleInterface(item);
            return QStringLiteral("%1 checkable=%2 role=%3")
                .arg(QLatin1String(name))
                .arg(item->property("checkable").toBool())
                .arg(iface ? static_cast<int>(iface->role()) : -1);
        };
        QStringList commands;
        QStringList expectedCommands;
        for (const auto *name : {"saveDraft", "markResolved", "undoCommand", "redoCommand", "openHandoff",
                                 "previousUndecided", "undecidedCounter", "nextUndecided"}) {
            commands << describe(name);
            expectedCommands << QStringLiteral("%1 checkable=0 role=%2")
                                    .arg(QLatin1String(name))
                                    .arg(static_cast<int>(QAccessible::Button));
        }
        for (const auto *name : {"navigateMenu"}) {
            commands << describe(name);
            expectedCommands << QStringLiteral("%1 checkable=0 role=%2")
                                    .arg(QLatin1String(name))
                                    .arg(static_cast<int>(QAccessible::ButtonMenu));
        }
        QStringList toggles;
        QStringList expectedToggles;
        for (const auto *name : {"toggleFileList"}) {
            toggles << describe(name);
            expectedToggles << QStringLiteral("%1 checkable=1 role=%2")
                                   .arg(QLatin1String(name))
                                   .arg(static_cast<int>(QAccessible::CheckBox));
        }
        test_support::fileToolbarControl(fixture.window, "copyResult");
        for (const auto *name : {"copyResult", "pasteResult", "discardUnsaved", "sourceChoicesMenu"}) {
            commands << describe(name);
            expectedCommands << QStringLiteral("%1 checkable=0 role=%2")
                                    .arg(QLatin1String(name))
                                    .arg(static_cast<int>(QAccessible::MenuItem));
        }
        toggles << describe("showSourceChoices");
        expectedToggles
            << QStringLiteral("showSourceChoices checkable=1 role=%1").arg(static_cast<int>(QAccessible::MenuItem));
        if (commands != expectedCommands || toggles != expectedToggles)
            throw std::runtime_error(
                ("commands:\n" + commands.join('\n') + "\ntoggles:\n" + toggles.join('\n')).toStdString());
        CHECK(commands == expectedCommands && toggles == expectedToggles);
        auto *discard = fixture.item("discardUnsaved");
        auto *discardFace = QAccessible::queryAccessibleInterface(discard);
        CHECK(discardFace && discardFace->role() == QAccessible::MenuItem);
        QTest::keyClick(fixture.window, Qt::Key_Escape);
        settle([&] { return !test_support::namedButton(fixture.window->contentItem(), QStringLiteral("copyResult")); });
        click(fixture, "navigateMenu");
        auto *difference = test_support::waitForLayout(fixture.window, QStringLiteral("previousDifference"), 60);
        auto *differenceFace = QAccessible::queryAccessibleInterface(difference);
        CHECK(differenceFace && differenceFace->role() == QAccessible::MenuItem);
        QTest::keyClick(fixture.window, Qt::Key_Escape);
    });
    scenes.run("a named command overflows as a menu item and closes after one activation", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller, test_support::choiceFile("left\n", "right\n", "original\n"));
        // Both keys are one burst of typing, which one undo takes back.
        const auto beforeTyping = fixture.file().current();
        type(fixture, "ab");
        auto *actions = fixture.object("resultEditActions");
        auto *undo = actions->property("undo").value<QObject *>();
        CHECK(undo);
        QSignalSpy triggered(undo, SIGNAL(triggered(QObject *)));
        CHECK(triggered.isValid());
        auto *toolbar = fixture.item("fileToolBar");
        // Constrain the actual toolbar, regardless of the window's minimum width.
        // Save and Mark resolved keep their compact buttons; Undo must overflow.
        QQmlExpression narrow(qmlContext(toolbar), toolbar, QStringLiteral("Layout.maximumWidth = 100"));
        narrow.evaluate();
        CHECK(!narrow.hasError());
        auto *more = test_support::waitForStable(
            fixture.window, "file toolbar overflow",
            [&] { return test_support::namedButton(toolbar, QStringLiteral("More Actions")); }, 60);
        clickItem(fixture, more);
        auto *entry = test_support::waitForStable(
            fixture.window, "overflowed Undo",
            [&] { return test_support::namedButton(fixture.window->contentItem(), QStringLiteral("undoCommand")); },
            60);
        CHECK(entry->objectName() == "undoCommand");
        auto *menu = entry->property("containingMenu").value<QObject *>();
        CHECK(menu && menu->property("visible").toBool());
        auto *accessible = QAccessible::queryAccessibleInterface(entry);
        CHECK(accessible && accessible->role() == QAccessible::MenuItem);
        CHECK(accessible->text(QAccessible::Name) == "Undo");
        clickItem(fixture, entry);
        settle([&] { return !menu->property("visible").toBool(); });
        CHECK(triggered.count() == 1);
        // Dismissing the menu does not acknowledge the asynchronous Undo commit.
        fixture.settleCommand();
        CHECK(fixture.file().current().draft == beforeTyping.draft);
    });
    scenes.run("resizing earlier context and collapsed choices preserve current sources and manual work", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        CHECK(commandResult(controller, controller.commands()->editResult("choices", "1", 0, 0, "manual prefix\n")));
        const auto before = fixture.file().current();
        const auto left = fixture.item("stage2Text")->property("text");
        const auto right = fixture.item("stage3Text")->property("text");
        CHECK(!fixture.item("earlierText")->isVisible());
        CHECK(fixture.item("showEarlier")->property("enabled").toBool());
        CHECK(fixture.item("showEarlier")->setProperty("checked", true));
        settle([&] { return fixture.item("earlierText")->isVisible(); });
        CHECK(fixture.item("earlierText")->property("readOnly").toBool());
        CHECK(fixture.item("earlierText")->property("text").toString().toStdString()
              == fixture.file().snapshots()->earlier->worktree.utf8);
        // The source choices start shown in the gutters; collapse them for the resize below.
        CHECK(fixture.item("scopedChoices")->isVisible());
        click(fixture, "showSourceChoices");
        settle([&] { return !fixture.item("scopedChoices")->isVisible(); });
        CHECK(fixture.item("showEarlier")->setProperty("checked", false));
        auto *pane = fixture.item("stage2Viewport")->parentItem()->parentItem();
        const auto width = pane->width();
        QQmlExpression resize(qmlContext(pane), pane, QStringLiteral("SplitView.preferredWidth = %1").arg(width + 80));
        resize.evaluate();
        if (resize.hasError()) throw std::runtime_error(resize.error().toString().toStdString());
        settle([&] { return pane->width() > width + 20; });
        fixture.window->resize(1700, 1150);
        settle([&] { return fixture.item("comparisonPanes")->width() > 1200; });
        CHECK(fixture.item("stage2Text")->property("text") == left
              && fixture.item("stage3Text")->property("text") == right);
        CHECK(!fixture.item("earlierText")->isVisible() && !fixture.item("scopedChoices")->isVisible());
        CHECK(fixture.text().toStdString() == before.draft.text);
        CHECK(fixture.file().current().id == before.id && fixture.file().current().draft == before.draft);
        checkRecovered(*controller.store(), *controller.files(), before.draft);
    });
    scenes.run("unavailable earlier context stays optional and leaves both current sources visible", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller, test_support::choiceFile());
        const auto before = fixture.file().current();
        CHECK(!fixture.item("showEarlier")->property("enabled").toBool());
        CHECK(fixture.item("showEarlier")->property("text").toString().contains("unavailable"));
        CHECK(fixture.item("showEarlier")->setProperty("checked", true));
        CHECK(!fixture.item("earlierText")->isVisible());
        CHECK(fixture.item("stage2Text")->isVisible() && fixture.item("stage3Text")->isVisible());
        CHECK(fixture.file().current().id == before.id && fixture.file().current().draft == before.draft);
    });
}

}

void comparison_scene::addLayoutCases(Groups groups)
{
    addNativeLayoutCases(groups.scenes);
    addSourceChoiceLayoutCases(groups.scenes);
    addWholeFileCases(groups.scenes);
    addReadingStateLayoutCases(groups.scenes);
    addComparisonLayoutCases(groups.scenes);
}

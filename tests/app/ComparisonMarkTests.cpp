// What the panes paint around the text: gutter glyphs, provenance, connector bands and their handles.
#include "ComparisonCases.h"
#include "ComparisonEditor.h"
#include "ComparisonGeometry.h"
#include "ComparisonMarks.h"
#include "ComparisonTextProbes.h"
#include "fixtures/AppSession.h"
#include "fixtures/Await.h"
#include "fixtures/WarningCapture.h"

using test_support::commandResult;

using namespace comparison_scene;

namespace {
struct Painted {
    QSet<QString> kinds;
    int unmarked = 0;
};
Painted paintedGlyphs(Fixture &fixture, const std::string &pane, const QMap<QString, QString> &glyphs)
{
    Painted found;
    QMap<QPair<int, QString>, QString> shown;
    for (auto *glyph : fixture.item((pane + "GutterMarkerSlot").c_str())->childItems()) {
        if (glyph->isVisible() && glyph->property("kind").isValid())
            shown.insert({glyph->property("line").toInt(), glyph->property("kind").toString()},
                         glyph->property("text").toString());
    }
    for (const auto *suffix : {"BackgroundsLines", "BackgroundsGaps"}) {
        for (auto *fill : fixture.item((pane + suffix).c_str())->childItems()) {
            if (!fill->isVisible() || !fill->property("line").isValid()) continue;
            const auto kind = fill->property("kind").toString();
            found.kinds.insert(kind);
            const auto line = fill->property("line").toInt();
            const auto glyph = shown.value({line, kind});
            if (QString::fromLatin1(suffix) == "BackgroundsGaps") {
                const auto lineKind =
                    qmlValue(fixture.item((pane + "Gutter").c_str()), QStringLiteral("lineKind(%1)").arg(line))
                        .toString();
                if (!lineKind.isEmpty()) {
                    const auto description = qmlValue(fixture.item((pane + "Gutter").c_str()),
                                                      QStringLiteral("lineDescription(%1)").arg(line))
                                                 .toString()
                                                 .contains(QStringLiteral("Unmatched lines at this boundary"));
                    if (shown.value({line, lineKind}) != glyphs.value(lineKind)
                        || shown.contains({line, QStringLiteral("removed")}) || !description)
                        ++found.unmarked;
                    continue;
                }
            }
            if (glyph.isEmpty() || glyph != glyphs.value(kind)) ++found.unmarked;
        }
    }
    return found;
}
}

namespace {
void addGutterMarkCases(Group &scenes)
{
    scenes.run("every coloured line has a gutter glyph of its kind", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller,
                        test_support::choiceFile("header\nleft first\nshared\ntail\n",
                                                 "header\nright first\nshared\nright extra\ntail\n"));
        const QMap<QString, QString> glyphs{{"conflict", "!"},
                                            {"manual", "m"},
                                            {"accepted", QString(QChar(0x2713))},
                                            {"ignored", QString(QChar(0x00d7))},
                                            {"removed", QString(QChar(0x2212))}};
        // Each coloured line has one state glyph. A gap on that same line
        // is described by the glyph instead of adding a second symbol.
        const auto expect = [&](const std::string &pane, const QSet<QString> &kinds) {
            settleFor(pane + " diff colours and glyphs", [&] {
                const auto found = paintedGlyphs(fixture, pane, glyphs);
                return found.kinds == kinds && found.unmarked == 0;
            });
            CHECK(paintedGlyphs(fixture, pane, glyphs).unmarked == 0);
        };
        // With no earlier version every section is a Git conflict, so at launch each undecided
        // range takes the conflict kind in all panes; the right source's extra line is a gap in the result.
        expect("stage2", {"conflict"});
        expect("result", {"conflict", "removed"});
        expect("stage3", {"conflict"});
        auto *slot = fixture.item("resultGutterMarkerSlot");
        int gapGlyphs = 0;
        for (auto *glyph : slot->childItems()) {
            if (glyph->isVisible() && glyph->property("kind").toString() == "removed") {
                ++gapGlyphs;
                CHECK(glyph->x() + glyph->width() < slot->width());
            }
        }
        int describedGaps = 0;
        for (auto *fill : fixture.item("resultBackgroundsGaps")->childItems()) {
            if (!fill->isVisible() || !fill->property("line").isValid()) continue;
            const auto line = fill->property("line").toInt();
            if (!qmlValue(fixture.item("resultGutter"), QStringLiteral("lineKind(%1)").arg(line)).toString().isEmpty())
                ++describedGaps;
        }
        CHECK(gapGlyphs + describedGaps > 0);
        // Taking the left side decides every region, and typing in an accepted line marks it manual.
        // A source pane does not mark a hand edit, so the edited region's source lines lose their
        // colour; the right's extra line stays ignored.
        const auto revision = [&] { return QString::number(fixture.file().current().id); };
        CHECK(test_support::previewResult(
            controller,
            controller.choices()->previewWholeFile("choices", revision(), ChoicePreviewFlow::Side::LeftSide)));
        CHECK(commandResult(controller, controller.choices()->applyWholeFile()));
        const auto at = static_cast<int>(fixture.text().indexOf("left first"));
        CHECK(commandResult(controller, controller.commands()->editResult("choices", revision(), at, at + 4, "LEFT")));
        expect("stage2", {});
        expect("result", {"manual", "removed"});
        // the right's extra line is ignored. Its glyph stays, its text
        // takes the disabled colour, and it gets no background fill.
        expect("stage3", {});
        const auto ignoredTinted = [&] {
            const auto stage3 = paintedMarks(fixture, "stage3");
            const auto ignored = stage3.glyphs.keys(QStringLiteral("ignored"));
            return !ignored.isEmpty() && stage3.tinted.keys() == ignored
                && std::none_of(ignored.begin(), ignored.end(),
                                [&](int line) { return stage3.backgrounds.contains(line); });
        };
        settleFor("stage3 ignored tint", ignoredTinted);
        CHECK(ignoredTinted());
    });
    scenes.run("gutter delegates detach without anchor errors", [] {
        const test_support::WarningCapture anchorErrors([](const QString &message) {
            return message.contains(QStringLiteral("LineGutter.qml"))
                && message.contains(QStringLiteral("Cannot read property 'right' of null"));
        });
        {
            Application controller(test_support::windowConfig());
            Fixture fixture(controller);
            settlePanes(fixture);
            auto *gutter = fixture.item("resultGutter");
            CHECK(qmlValue(gutter, QStringLiteral("rowSlots.count")).toInt() > 0);
            qmlValue(gutter, QStringLiteral("rowSlots.clear()"));
            CHECK(qmlValue(gutter, QStringLiteral("rowSlots.count")).toInt() == 0);
            qmlValue(gutter, QStringLiteral("rows = []"));
            qmlValue(gutter, QStringLiteral("invalidate()"));
            settleFor("gutter rows restored",
                      [&] { return qmlValue(gutter, QStringLiteral("rowSlots.count")).toInt() > 0; });
        }
        // The scene's delegates detach as the deferred deletes run.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::sendPostedEvents();
        CHECK_EQ(anchorErrors.count(), 0);
    });
}

void addPassageStyleCases(Group &scenes)
{
    scenes.run(
        "a hand edit outside every region shows the neutral background, one m glyph and inspectable provenance", [] {
            Application controller(test_support::windowConfig());
            Fixture fixture(controller,
                            test_support::choiceFile("header\nleft first\nshared\ntail\n",
                                                     "header\nright first\nshared\nright extra\ntail\n"));
            const auto revision = [&] { return QString::number(fixture.file().current().id); };
            CHECK(test_support::previewResult(
                controller,
                controller.choices()->previewWholeFile("choices", revision(), ChoicePreviewFlow::Side::LeftSide)));
            CHECK(commandResult(controller, controller.choices()->applyWholeFile()));
            // Line 1 is the header both sides share, so no choice region covers it.
            const auto header = [&](const QString &background, const QString &glyph, const QString &letter) {
                const auto marks = paintedMarks(fixture, "result");
                return marks.backgrounds.value(1) == background && marks.glyphs.value(1) == glyph
                    && marks.letters.value(1) == letter;
            };
            settleFor("the shared header before the edit", [&] { return header({}, {}, "B"); });
            CHECK(commandResult(controller, controller.commands()->editResult("choices", revision(), 0, 6, "HEADER")));
            settleFor("the hand-edited header", [&] { return header("manual", "manual", "m"); });
            CHECK(header("manual", "manual", "m"));
            const auto edited = fixture.file().correspondence()->handEditedRanges();
            CHECK((edited == std::vector<ByteRange>{{0, 6}}));
            // Undo and redo take the marking with the revision.
            CHECK(commandResult(controller, controller.commands()->undo("choices", revision())));
            settleFor("the header after undo", [&] { return header({}, {}, "B"); });
            CHECK(header({}, {}, "B"));
            CHECK(commandResult(controller, controller.commands()->redo("choices", revision())));
            settleFor("the header after redo", [&] { return header("manual", "manual", "m"); });
            CHECK(header("manual", "manual", "m"));
            // The fill is the theme's neutral background.
            int filled = 0;
            for (auto *fill : fixture.item("resultBackgroundsLines")->childItems()) {
                if (!fill->isVisible() || fill->property("line").toInt() != 1) continue;
                ++filled;
                CHECK(fill->property("color").value<QColor>()
                      == qmlValue(fill, QStringLiteral("Kirigami.Theme.neutralBackgroundColor")).value<QColor>());
            }
            CHECK(filled == 1);
        });
    {
        // The batch fixture's result is the common earlier version. Git merged the
        // left change on line 2 and the right change on line 4, so they have no
        // choice and no mark; line 6 is the only Git conflict.
        // The result's letters name the sources each line equals; line 6 equals neither.
        const QMap<int, QString> launchLetters{{1, "B"}, {2, "R"}, {3, "B"}, {4, "L"}, {5, "B"}, {7, "B"}};
        auto leftLetters = launchLetters;
        leftLetters.insert(6, "L");
        // One scoped choice on the left section of the line 6 conflict: the action,
        // the states the left and right sections there end in, and what each pane
        // then paints. A decided side is marked accepted or ignored on its source
        // lines, and an undecided one keeps the conflict role. The result's line 6
        // stays a conflict until both sections are decided.
        struct Choice {
            QString name;
            ChoicePreviewFlow::Action action;
            QString leftState;
            QString rightState;
            bool resultChanges;
            PaneMarks stage2;
            PaneMarks result;
            PaneMarks stage3;
        };
        const std::array<Choice, 3> choices{{
            {"accept", ChoicePreviewFlow::Action::Accept, "accepted", "undecided", true,
             regionMarks({}, {}, "accepted"), regionMarks({}, {}, "conflict", leftLetters),
             regionMarks({}, {}, "conflict")},
            {"ignore", ChoicePreviewFlow::Action::Ignore, "ignored", "undecided", false, regionMarks({}, {}, "ignored"),
             regionMarks({}, {}, "conflict", launchLetters), regionMarks({}, {}, "conflict")},
            {"resolve", ChoicePreviewFlow::Action::ResolveUsingSide, "accepted", "ignored", true,
             regionMarks({}, {}, "accepted"), regionMarks({}, {}, "accepted", leftLetters),
             regionMarks({}, {}, "ignored")},
        }};
        for (const auto &choice : choices) {
            // regionMarks gives an ignored line a tinted text and no background,
            // so undo also checks that the tint goes. Each check expects lines 2
            // and 4 unmarked: no colour, glyph or decided state.
            scenes.run(
                "a scoped " + choice.name.toStdString()
                    + " on the conflict repaints all three panes and provenance, and undo and redo restore them",
                [choice, launchLetters] {
                    Application controller(test_support::windowConfig());
                    Fixture fixture(controller);
                    settlePanes(fixture);
                    expectMarks(fixture, "at launch", "stage2", regionMarks({}, {}, "conflict"));
                    expectMarks(fixture, "at launch", "result", regionMarks({}, {}, "conflict", launchLetters));
                    expectMarks(fixture, "at launch", "stage3", regionMarks({}, {}, "conflict"));
                    const auto before = fixture.text();
                    const auto &target =
                        test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section);
                    CHECK(test_support::previewResult(
                        controller,
                        controller.choices()->previewChoice("choices", QString::number(fixture.file().current().id),
                                                            QString::fromStdString(target.source.contributionId),
                                                            choice.action)));
                    CHECK(commandResult(controller, controller.choices()->applyChoice(true)));
                    CHECK((fixture.text() != before) == choice.resultChanges);
                    if (choice.resultChanges) CHECK(fixture.text().contains(QStringLiteral("\nleft conflict\n")));
                    // Only the conflict's sections are choices. Both scopes of a
                    // section share its decisions, so they end in the same state.
                    int chosen = 0;
                    for (const auto &entry : controller.selectedFile()->comparison()->contributions()) {
                        const auto &region = entry;
                        if (region.sourceLineBegin != 6)
                            throw std::runtime_error(region.id.toStdString() + " is a choice on line "
                                                     + std::to_string(region.sourceLineBegin));
                        const bool left = region.side == "stage2";
                        chosen += left;
                        const auto expected = left ? choice.leftState : choice.rightState;
                        if (region.state != expected)
                            throw std::runtime_error(region.id.toStdString() + " is " + region.state.toStdString()
                                                     + ", not " + expected.toStdString());
                    }
                    CHECK(chosen == 2);
                    if (choice.name == "resolve")
                        CHECK(qmlValue(fixture.item("comparisonView"),
                                       QStringLiteral("resultSections.decisions[6].label"))
                                  .toString()
                              == "Left accepted, Right ignored");
                    const auto when = "after " + choice.name.toStdString();
                    expectMarks(fixture, when, "stage2", choice.stage2);
                    expectMarks(fixture, when, "result", choice.result);
                    expectMarks(fixture, when, "stage3", choice.stage3);
                    // Undo returns every pane to the undecided look of launch.
                    const auto revision = [&] { return QString::number(fixture.file().current().id); };
                    CHECK(commandResult(controller, controller.commands()->undo("choices", revision())));
                    CHECK(fixture.text() == before);
                    const auto undone = "after undoing " + choice.name.toStdString();
                    expectMarks(fixture, undone, "stage2", regionMarks({}, {}, "conflict"));
                    expectMarks(fixture, undone, "result", regionMarks({}, {}, "conflict", launchLetters));
                    expectMarks(fixture, undone, "stage3", regionMarks({}, {}, "conflict"));
                    // Redo brings the choice back on the conflict alone.
                    CHECK(commandResult(controller, controller.commands()->redo("choices", revision())));
                    const auto redone = "after redoing " + choice.name.toStdString();
                    expectMarks(fixture, redone, "stage2", choice.stage2);
                    expectMarks(fixture, redone, "result", choice.result);
                    expectMarks(fixture, redone, "stage3", choice.stage3);
                });
        }
    }
}

void addConnectorMarkCases(Group &scenes)
{
    scenes.run("only a conflict's passages get a band from their source lines to their result lines", [] {
        // In the batch fixture the left source differs from the result on lines 2
        // and 6 and the right source on lines 4 and 6. Git merged lines 2 and 4,
        // which get no band; line 6 is an undecided Git conflict.
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        settlePanes(fixture);
        const std::vector<std::string> left{"conflict 6-7>6-7"};
        const std::vector<std::string> right{"conflict 6-7>6-7"};
        expectBands(fixture, "at launch", "stage2", left);
        expectBands(fixture, "at launch", "stage3", right);
        // A scoped choice on the left section of the line 6 conflict redraws that
        // band in its decided state, and undo and redo restore each look. The
        // right section stays undecided, so its band keeps the conflict role, and
        // lines 2 and 4 get no band throughout.
        struct Choice {
            QString name;
            ChoicePreviewFlow::Action action;
            std::vector<std::string> left;
            std::vector<std::string> right;
        };
        const std::array<Choice, 2> choices{{
            {"accept", ChoicePreviewFlow::Action::Accept, {"accepted 6-7>6-7"}, right},
            {"ignore", ChoicePreviewFlow::Action::Ignore, {"ignored 6-7>6-7"}, right},
        }};
        for (const auto &choice : choices) {
            // The conflict's left section is the only left section choice.
            const auto &target = test_support::choiceTarget(fixture.file(), SourceSide::Stage2, ChoiceScope::Section);
            CHECK(test_support::previewResult(
                controller,
                controller.choices()->previewChoice("choices", QString::number(fixture.file().current().id),
                                                    QString::fromStdString(target.source.contributionId),
                                                    choice.action)));
            CHECK(commandResult(controller, controller.choices()->applyChoice(true)));
            const auto when = "after " + choice.name.toStdString();
            expectBands(fixture, when, "stage2", choice.left);
            expectBands(fixture, when, "stage3", choice.right);
            CHECK(commandResult(controller,
                                controller.commands()->undo("choices", QString::number(fixture.file().current().id))));
            const auto undone = "after undoing " + choice.name.toStdString();
            expectBands(fixture, undone, "stage2", left);
            expectBands(fixture, undone, "stage3", right);
            CHECK(commandResult(controller,
                                controller.commands()->redo("choices", QString::number(fixture.file().current().id))));
            expectBands(fixture, "after redo", "stage2", choice.left);
            expectBands(fixture, "after redo", "stage3", choice.right);
            CHECK(commandResult(controller,
                                controller.commands()->undo("choices", QString::number(fixture.file().current().id))));
            expectBands(fixture, "after undoing redo", "stage2", left);
            expectBands(fixture, "after undoing redo", "stage3", right);
        }
    });
    scenes.run("a conflict's bands join only its own lines to its marker block, never the clean lines beside them", [] {
        // Git writes the block on result lines 4-13 and merges lines 1-3 above it cleanly. The
        // conflict is left lines 3-4 and right lines 4-5. The right side's correspondence
        // passage for its clean blank line 3 reaches the block: it pairs that line with result
        // lines 3-10. No band may cover right line 3 or result line 3.
        Application controller(test_support::windowConfig());
        Fixture fixture(controller,
                        test_support::diff3File("title\n\nintro edited\n\nnext\n",
                                                "title\ntitle\n\nadded\nintro\nnext\n", "title\n\nintro\n\nnext\n",
                                                test_support::ConflictStyle::Diff3));
        settlePanes(fixture);
        // Folded, each side has one band from its conflict lines to the block's one row.
        const auto expectFolded = [&](const std::string &when) {
            const auto expect = [&](const std::string &side, const std::string &band) {
                test_support::waitUntil([&] { return bandLines(fixture, side) == std::vector<std::string>{band}; },
                                        [&] {
                                            std::string drawn;
                                            for (const auto &line : bandLines(fixture, side)) drawn += " " + line;
                                            return when + ", the " + side + " handle draws" + drawn + ", not " + band;
                                        });
            };
            expect("stage2", "conflict 3-5>4-14");
            expect("stage3", "conflict 4-6>4-14");
        };
        expectFolded("at launch");
        // With the markers shown, each passage of the conflict has its own band. The right
        // side's blank line 3 has none, and no band reaches result line 3.
        auto *toggle = fixture.object("showConflictMarkers");
        CHECK(QMetaObject::invokeMethod(toggle, "trigger"));
        expectBands(fixture, "with the markers shown", "stage2",
                    {"conflict 3-3>4-5", "conflict 3-4>5-6", "conflict 4-5>6-14"});
        expectBands(fixture, "with the markers shown", "stage3", {"conflict 4-6>11-13", "conflict 6-6>13-14"});
        CHECK(QMetaObject::invokeMethod(toggle, "trigger"));
        expectFolded("with the markers folded again");
        // Use left removes the block. The left side's accepted lines and the right side's
        // ignored lines both join the left text on result lines 4-5. The right side's passage
        // still holds its blank line 3 and result line 3, and the bands still leave them out.
        const auto section = fixture.file().markerSections().front().sections.front();
        const auto left = fixture.file().catalogue().section(section, SourceSide::Stage2)->source.contributionId;
        const auto file = [&] { return QString::number(fixture.file().current().id); };
        CHECK(test_support::previewResult(
            controller,
            controller.choices()->previewChoice("choices", file(), QString::fromStdString(left),
                                                ChoicePreviewFlow::Action::ResolveUsingSide)));
        CHECK(commandResult(controller, controller.choices()->applyChoice(true)));
        fixture.settleCommand();
        CHECK(fixture.text() == "title\ntitle\n\nintro edited\n\nnext\n");
        expectBands(fixture, "after Use left", "stage2", {"accepted 3-5>4-6"});
        expectBands(fixture, "after Use left", "stage3", {"ignored 4-6>4-6"});
        CHECK(commandResult(controller, controller.commands()->undo("choices", file())));
        expectFolded("after undo");
    });
    scenes.run("hover raises counterpart backgrounds and connector bands", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        settlePanes(fixture);
        const auto bands = paintedBands(fixture, "stage2");
        CHECK(!bands.empty());
        const auto &band = bands.front();
        auto *source = fixture.item("stage2Viewport");
        auto *editor = fixture.item("resultText");
        select(fixture, 0, 3);
        const auto selectionStart = editor->property("selectionStart");
        const auto selectionEnd = editor->property("selectionEnd");
        const auto cursor = editor->property("cursorPosition");
        const auto before = fixture.file().current();
        const auto point =
            source
                ->mapToScene(QPointF(source->width() / 2,
                                     (band.sourceTop + band.sourceBottom) / 2 - source->mapToScene(QPointF()).y()))
                .toPoint();
        const auto previous = fixture.item("stage2Backgrounds")->property("current");
        QTest::mouseMove(fixture.window, point);
        const auto highlighted = [&](const char *name, int line) {
            auto *layer = fixture.item(name);
            const auto color = qmlValue(layer, "Kirigami.Theme.highlightColor").value<QColor>();
            for (auto *fill : fixture.item((std::string(name) + "Current").c_str())->childItems()) {
                if (fill->isVisible() && fill->property("line").toInt() == line
                    && fill->property("color").value<QColor>() == color)
                    return true;
            }
            return false;
        };
        settleFor("hover counterpart", [&] {
            return highlighted("stage2Backgrounds", band.sourceBegin)
                && highlighted("resultBackgrounds", band.resultBegin);
        });
        bool raisedBand = false;
        for (auto *item : fixture.item("stage2Bands")->childItems()) raisedBand |= item->property("current").toBool();
        CHECK(raisedBand);
        CHECK(editor->property("selectionStart") == selectionStart);
        CHECK(editor->property("selectionEnd") == selectionEnd);
        CHECK(editor->property("cursorPosition") == cursor);
        CHECK(fixture.file().current().id == before.id);
        CHECK(fixture.file().current().draft == before.draft);
        QTest::mouseMove(fixture.window, QPoint(1, 1));
        settleFor("hover clears", [&] { return fixture.item("stage2Backgrounds")->property("current") == previous; });
    });
    scenes.run("the band handles drag to resize the panes and stay out of the focus chain", [] {
        Application controller(test_support::windowConfig());
        Fixture fixture(controller);
        settlePanes(fixture);
        auto *handle = fixture.item("stage2Connector");
        auto *left = fixture.item("stage2Viewport");
        auto *result = fixture.item("resultViewport");
        auto *other = fixture.item("stage3Connector");
        CHECK(handle != other && handle->width() > 0 && !handle->activeFocusOnTab());
        // Tabbing through the window reaches neither handle nor any of its bands.
        auto *first = fixture.window->contentItem()->nextItemInFocusChain();
        auto *item = first;
        for (int step = 0; item && step < 1000; ++step) {
            CHECK(item != handle && item != other && !handle->isAncestorOf(item) && !other->isAncestorOf(item));
            item = item->nextItemInFocusChain();
            if (item == first) break;
        }
        CHECK(item == first);
        // Dragging the handle widens the left source at the expense of the right
        // source, which fills the split, and leaves the result as it was.
        auto *right = fixture.item("stage3Viewport");
        const auto bandsBefore = bandLines(fixture, "stage2");
        // Git merged line 2 cleanly, so the conflict on line 6 has the only band.
        CHECK(bandsBefore == (std::vector<std::string>{"conflict 6-7>6-7"}));
        const auto leftWidth = left->width();
        const auto resultWidth = result->width();
        const auto rightWidth = right->width();
        const auto from = handle->mapToScene(QPointF(handle->width() / 2, handle->height() / 2)).toPoint();
        QTest::mousePress(fixture.window, Qt::LeftButton, Qt::NoModifier, from);
        for (int step = 1; step <= 10; ++step) QTest::mouseMove(fixture.window, QPoint(from.x() + 8 * step, from.y()));
        QTest::mouseRelease(fixture.window, Qt::LeftButton, Qt::NoModifier, QPoint(from.x() + 80, from.y()));
        settle([&] { return std::abs(left->width() - (leftWidth + 80)) < 2; });
        CHECK(std::abs(result->width() - resultWidth) < 1 && std::abs(right->width() - (rightWidth - 80)) < 2);
        expectBands(fixture, "after the drag", "stage2", bandsBefore);
    });
}

}

void comparison_scene::addMarkCases(Groups groups)
{
    addGutterMarkCases(groups.scenes);
    addPassageStyleCases(groups.scenes);
    addConnectorMarkCases(groups.scenes);
}

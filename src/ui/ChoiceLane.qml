// The range context menus of one source pane. Source panes carry no choice buttons: the
// source text's context-menu gestures open the menu of the range under the request. An
// empty range (a deletion) has no line of its own; its hit zone is the thin rule at its
// line boundary, where LineBackgrounds and the connector bands draw it: between the lines
// around the removed text, or after the last line at the end of the file. The next line
// does not reach it.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import org.kde.kirigami as Kirigami

Item {
    id: lane
    required property SourcePane pane
    required property ComparisonPresentation presentation
    // Joined section commands and their precise line scopes.
    required property list<comparisonRow> rows
    required property var rowModel
    // Whether the file takes choices now: it can be edited and no input is composing.
    required property bool choosing
    signal chosen(target: string, action: int)
    signal focused(target: string, active: bool)
    // How far, in either direction, a pointer may be from a boundary rule and still reach it.
    readonly property real ruleTolerance: Kirigami.Units.smallSpacing
    // Whether a pointer at document y reaches the boundary rule at line.
    function onRule(line: int, y: real): bool {
        return Math.abs(y - pane.blocks.yAtLine(line)) <= ruleTolerance
    }
    // The index in rows of the empty range whose rule a pointer at document y reaches, or -1.
    // Hover resolves through this too, so it reaches the range that the menu opens.
    function ruleAt(y: real): int {
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].line === rows[i].end && onRule(rows[i].line, y))
                return i
        }
        return -1
    }
    // The index in rows of the range a menu request reaches, or -1. A pointer request
    // gives {y}, its document y in the source text; a keyboard request gives {position},
    // the cursor's character position. A pointer within ruleTolerance of an empty range's
    // rule reaches that range first. The keyboard reaches an empty range with the cursor
    // at its boundary, where no other range holds the cursor's line.
    function rangeAt(request: var): int {
        const blocks = pane.blocks
        const pointer = request.y !== undefined
        const line = pointer ? Math.floor(blocks.lineAtY(request.y)) : blocks.lineAt(request.position)
        const rule = pointer ? ruleAt(request.y) : -1
        if (rule >= 0)
            return rule
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].line < rows[i].end && line >= rows[i].line && line < rows[i].end)
                return i
        }
        if (!pointer) {
            for (let i = 0; i < rows.length; ++i) {
                if (rows[i].line === rows[i].end && rows[i].choice.sourceUtf16Begin === request.position)
                    return i
            }
        }
        return -1
    }
    // Context inspection uses the source editor, including decided ranges and
    // precise lines after a range's first row. The popup never anchors to chrome
    // that disappears when a choice completes.
    function openMenuAt(request: var, x: real, y: real): bool {
        if (!visible)
            return false
        const index = rangeAt(request)
        const row = index < 0 ? null : menus.itemAt(index) as ChoiceMenu
        return !!row && row.openMenuAt(pane.editor, x, y)
    }
    Repeater {
        id: menus
        model: lane.rowModel
        delegate: ChoiceMenu {
            presentation: lane.presentation
            choosing: lane.choosing
            contextEditor: lane.pane.editor
            edits: lane.pane.edits
            onFocused: (target, active) => lane.focused(target, active)
            onChosen: (target, action) => lane.chosen(target, action)
        }
    }
}

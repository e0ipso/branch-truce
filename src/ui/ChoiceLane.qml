// The range context menus of one source pane. Source panes carry no choice buttons: the
// source text's context-menu gestures open the menu of the range under the requested line.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App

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
    // Context inspection uses the source editor, including decided ranges and
    // precise lines after a range's first row. The popup never anchors to chrome
    // that disappears when a choice completes.
    function openMenuForLine(line: int, x: real, y: real): bool {
        if (!visible)
            return false
        for (let i = 0; i < rows.length; ++i) {
            if (line >= rows[i].line && line < Math.max(rows[i].line + 1, rows[i].end)) {
                const row = menus.itemAt(i) as ChoiceMenu
                return !!row && row.openMenuAt(pane.editor, x, y)
            }
        }
        return false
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

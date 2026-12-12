// The Result actions of each unresolved conflict, on the conflict's first Result row: the
// folded marker row, the opening marker line while the markers are shown, or the first row
// of the conflict's range when the file has no markers. The layer sits in the pane's
// Flickable over the text, takes its rows from the pane's gutter and scrolls with the text.
// The actions keep to the trailing edge of the text in view and take no row of their own.
// When the row in view has no room for the actions' text, they show their icons only. On a
// folded row, that room does not include the width that the row's label keeps (labelWidth).
// ResolvedBands reads widthAt to keep a band on the same row clear of them.
pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami

Item {
    id: actionRows
    required property LineGutter gutter
    // The unresolved conflicts by row line, each as ComparisonPresentation::conflicts
    // describes it; see ComparisonPresentation::resultSections.
    property var actions: ({})
    required property string leftName
    required property string rightName
    // Whether the file takes choices now: it can be edited and no input is composing.
    property bool choosing: false
    // The width the vertical scroll bar covers at the trailing edge of the view.
    property real trailingInset: 0
    // The width that the label of a folded row keeps at the leading edge; see FoldedRows.
    property real labelWidth: 0
    signal chosen(target: string, action: int)
    signal focused(target: string, active: bool)
    // Counts the row slots made, so a binding on widthAt sees slots made after it.
    property int slotsMade: 0
    readonly property real trailingEdge: actionRows.gutter.viewport.contentX
        + actionRows.gutter.viewport.width - actionRows.trailingInset - Kirigami.Units.smallSpacing
    readonly property real leadingEdge: actionRows.gutter.x + actionRows.gutter.width
    z: 2

    // The width of the actions on the gutter's row slot index, or 0 when that row has none.
    function widthAt(index: int): real {
        void actionRows.slotsMade
        const slot = rows.itemAt(index)
        return slot && slot.visible ? slot.width : 0
    }

    // Several conflicts may share a fold. A pointer over any of their buttons
    // takes precedence over keyboard focus elsewhere on that row.
    function hintAt(index: int): string {
        void actionRows.slotsMade
        const slot = rows.itemAt(index) as Loader
        const row = slot && slot.visible ? slot.item as Row : null
        if (!row) return ""
        let focusHint = ""
        for (const child of row.children) {
            const group = child as ConflictActions
            if (!group) continue
            if (group.pointerHint) return group.pointerHint
            focusHint = focusHint || group.focusHint
        }
        return focusHint
    }

    Item {
        objectName: actionRows.objectName + "Rows"
        anchors.fill: parent
        Repeater {
            id: rows
            model: actionRows.gutter.rowSlots
            onItemAdded: ++actionRows.slotsMade
            delegate: Loader {
                id: slot
                required property int index
                readonly property var modelData: actionRows.gutter.rows[index] || actionRows.gutter.noRow
                readonly property int line: modelData.number
                readonly property var conflicts: actionRows.actions[line] || []
                // The width before the actions that a folded row's label takes, with the gaps
                // on each side of it.
                readonly property real labelTaken: actionRows.gutter.folds[line]
                    ? actionRows.labelWidth + Kirigami.Units.smallSpacing + Kirigami.Units.largeSpacing : 0
                active: conflicts.length > 0
                visible: active
                y: modelData.top
                x: Math.max(actionRows.leadingEdge, actionRows.trailingEdge - width)
                sourceComponent: Row {
                    id: row
                    // The width of every conflict's actions with their text, with the gaps between.
                    readonly property real wideWidth: {
                        let taken = 0
                        for (const child of row.children) {
                            const conflictActions = child as ConflictActions
                            if (conflictActions) taken += conflictActions.wideWidth + row.spacing
                        }
                        return Math.max(0, taken - row.spacing)
                    }
                    spacing: Kirigami.Units.largeSpacing
                    Repeater {
                        model: slot.conflicts
                        delegate: ConflictActions {
                            required property var modelData
                            conflict: modelData
                            leftName: actionRows.leftName
                            rightName: actionRows.rightName
                            rowHeight: slot.modelData.height
                            compact: row.wideWidth > actionRows.trailingEdge - actionRows.leadingEdge - slot.labelTaken
                            choosing: actionRows.choosing
                            onChosen: (target, action) => actionRows.chosen(target, action)
                            onFocused: (target, active) => actionRows.focused(target, active)
                        }
                    }
                }
            }
        }
    }
}

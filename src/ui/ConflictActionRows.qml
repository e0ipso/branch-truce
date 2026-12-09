// The Result actions of each unresolved conflict, on the conflict's first Result row: the
// folded marker row, the opening marker line while the markers are shown, or the first row
// of the conflict's range when the file has no markers. The layer sits in the pane's
// Flickable over the text, takes its rows from the pane's gutter and scrolls with the text.
// The actions keep to the trailing edge of the text in view and take no row of their own.
pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami

Item {
    id: actionRows
    required property LineGutter gutter
    // The unresolved conflicts by row line, each as ComparisonPresentation::conflicts
    // describes it; see ComparisonPresentation::resultSections.
    property var actions: ({})
    // Whether the file takes choices now: it can be edited and no input is composing.
    property bool choosing: false
    // The width the vertical scroll bar covers at the trailing edge of the view.
    property real trailingInset: 0
    signal chosen(target: string, action: int)
    signal focused(target: string, active: bool)
    z: 2

    Item {
        objectName: actionRows.objectName + "Rows"
        anchors.fill: parent
        Repeater {
            model: actionRows.gutter.rowSlots
            delegate: Loader {
                id: slot
                required property int index
                readonly property var modelData: actionRows.gutter.rows[index] || actionRows.gutter.noRow
                readonly property int line: modelData.number
                readonly property var conflicts: actionRows.actions[line] || []
                readonly property real trailingEdge: actionRows.gutter.viewport.contentX
                    + actionRows.gutter.viewport.width - actionRows.trailingInset - Kirigami.Units.smallSpacing
                active: conflicts.length > 0
                visible: active
                y: modelData.top
                x: Math.max(actionRows.gutter.x + actionRows.gutter.width, trailingEdge - width)
                sourceComponent: Row {
                    spacing: Kirigami.Units.largeSpacing
                    Repeater {
                        model: slot.conflicts
                        delegate: ConflictActions {
                            required property var modelData
                            conflict: modelData
                            rowHeight: slot.modelData.height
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

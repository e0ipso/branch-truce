// The rows that stand for the result's folded conflict-marker blocks. A folded block keeps
// only its opening marker line in the layout, and its row lies over that line with the label
// "Unresolved conflict". The conflict's actions sit on the same row in ConflictActionRows.
// The layer sits in the pane's Flickable above the TextArea, takes its rows from the pane's
// gutter and scrolls with the text; the gutter, declared after it, keeps the line number and
// the glyph of the row. A row is current, as LineBackgrounds draws a line, when one of the
// [first, end) ranges in current meets any line of its block.
pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami

Item {
    id: foldedRows
    required property LineGutter gutter
    property var current: []
    z: 1
    PaneMarks { id: paneMarks }
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false

    Item {
        objectName: foldedRows.objectName + "Rows"
        anchors.fill: parent
        Repeater {
            model: foldedRows.gutter.rowSlots
            delegate: Loader {
                id: slot
                required property int index
                readonly property var modelData: foldedRows.gutter.rows[index] || foldedRows.gutter.noRow
                readonly property int line: modelData.number
                readonly property var fold: foldedRows.gutter.folds[line] || null
                active: fold !== null
                visible: active
                y: modelData.top
                width: foldedRows.width
                height: modelData.extent
                sourceComponent: Rectangle {
                    id: row
                    // Covers the opening marker line, which the buffer keeps.
                    color: Kirigami.Theme.negativeBackgroundColor
                    Accessible.role: Accessible.StaticText
                    Accessible.name: conflictLabel.text
                    Accessible.description: {
                        const folded = qsTr("Lines %1 to %2 are folded. Show conflict markers shows them.")
                            .arg(slot.line).arg(slot.fold ? slot.fold.last : slot.line)
                        const currentConflict = foldedRows.gutter.currentConflictDescription(slot.line)
                        return currentConflict ? folded + "\n" + currentConflict : folded
                    }
                    Rectangle {
                        anchors.fill: parent
                        visible: foldedRows.gutter.isCurrentConflictLine(slot.line)
                        color: foldedRows.gutter.currentConflictColor
                        opacity: DiffStyle.currentConflictTint
                    }
                    Rectangle {
                        anchors.fill: parent
                        visible: !!slot.fold && paneMarks.overlaps(foldedRows.current, slot.line, slot.fold.last)
                        color: Kirigami.Theme.highlightColor
                        opacity: 0.3
                    }
                    PlainLabel {
                        id: conflictLabel
                        objectName: "resultConflictRow-" + slot.line
                        // At the left edge of the text in view, however far the pane is scrolled.
                        x: foldedRows.gutter.x + foldedRows.gutter.width + Kirigami.Units.smallSpacing
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Unresolved conflict")
                        font.weight: Font.DemiBold
                        color: Kirigami.Theme.negativeTextColor
                    }
                }
            }
        }
    }
}

// The rows that stand for the result's folded conflict-marker blocks. A folded block keeps
// only its opening marker line in the layout, and its row lies over that line with the label
// "Unresolved conflict", or, when a line choice decided one side of a conflict in the block,
// which side is decided and which side is open. The conflict's actions sit on the same row
// in ConflictActionRows. The label ends before them and is elided to the width they leave.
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
    // The unresolved conflicts by row line; see ComparisonPresentation::resultSections.
    property var conflicts: ({})
    // The source names from the pane headers.
    property string leftName: ""
    property string rightName: ""
    // The open conflicts' actions on the same rows, which a label keeps clear of.
    property ConflictActionRows actionRows: null
    // The width of the whole "Unresolved conflict" label. The actions on a folded row show their
    // icons only when their text does not fit beside this width.
    readonly property real labelMinimum: Math.ceil(unresolvedText.implicitWidth)
    z: 1
    function rowLabel(line: int): string {
        const labels = []
        const conflicts = foldedRows.conflicts[line] || []
        for (let i = 0; i < conflicts.length; ++i) {
            const decided = conflicts[i].decided
            if (decided !== "left" && decided !== "right")
                continue
            const label = decided === "left"
                ? qsTr("Decided: %1 · Open: %2").arg(foldedRows.leftName).arg(foldedRows.rightName)
                : qsTr("Decided: %1 · Open: %2").arg(foldedRows.rightName).arg(foldedRows.leftName)
            if (labels.indexOf(label) < 0)
                labels.push(label)
        }
        return labels.length > 0 ? labels.join("; ") : qsTr("Unresolved conflict")
    }
    PaneMarks { id: paneMarks }
    // A hidden copy of the row label that measures "Unresolved conflict" in the label's font.
    PlainLabel {
        id: unresolvedText
        visible: false
        text: qsTr("Unresolved conflict")
        font.weight: Font.DemiBold
    }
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
                // The width the actions on this row take, with the gap before them.
                readonly property real actionsWidth: {
                    const taken = foldedRows.actionRows ? foldedRows.actionRows.widthAt(index) : 0
                    return taken > 0 ? taken + Kirigami.Units.largeSpacing : 0
                }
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
                    readonly property string status: foldedRows.rowLabel(slot.line)
                    Accessible.name: status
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
                        // The whole text, or elided to end before the actions on the row.
                        width: slot.actionsWidth > 0
                            ? Math.max(0, Math.min(implicitWidth,
                                foldedRows.actionRows.trailingEdge - slot.actionsWidth - x))
                            : implicitWidth
                        anchors.verticalCenter: parent.verticalCenter
                        readonly property string hint: foldedRows.actionRows
                            ? foldedRows.actionRows.hintAt(slot.index) : ""
                        text: hint || row.status
                        font.weight: Font.DemiBold
                        color: hint ? Kirigami.Theme.textColor : Kirigami.Theme.negativeTextColor
                    }
                }
            }
        }
    }
}

// Diff colours for one pane, painted under its text rather than as
// character formats. The layer sits in the pane's Flickable below the
// TextArea, takes its rows and marks from the pane's gutter and scrolls
// with the text. A gap is a thin rule on a line boundary. current lists
// the [first, end) line ranges of the transient decoration target, drawn
// above the current-conflict fill.
pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami

Item {
    id: backgrounds
    required property LineGutter gutter
    property var current: []
    readonly property real rule: Kirigami.Units.smallSpacing / 2
    z: -1
    enabled: false
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false
    PaneMarks { id: paneMarks }
    // Kirigami stops a disabled item from inheriting its parent's theme and gives
    // it the default Window set, so each fill under this disabled layer names
    // the View set itself.
    component Fill: Rectangle {
        Kirigami.Theme.colorSet: Kirigami.Theme.View
        Kirigami.Theme.inherit: false
    }
    Item {
        objectName: backgrounds.objectName + "Lines"
        anchors.fill: parent
        Repeater {
            model: backgrounds.gutter.rowSlots
            delegate: Fill {
                id: lineFill
                required property int index
                readonly property var modelData: backgrounds.gutter.rows[index] || backgrounds.gutter.noRow
                readonly property int line: modelData.number
                readonly property string kind: backgrounds.gutter.marks.lines[line] || ""
                // An ignored side gets no fill: its pane draws the text in disabledTextColor.
                visible: kind.length > 0 && DiffStyle.hasFill(kind)
                y: modelData.top
                width: backgrounds.width
                height: modelData.extent
                color: DiffStyle.background(kind, lineFill)
            }
        }
    }
    Item {
        objectName: backgrounds.objectName + "Gaps"
        anchors.fill: parent
        Repeater {
            model: backgrounds.gutter.rowSlots
            delegate: Fill {
                id: gapFill
                required property int index
                readonly property var modelData: backgrounds.gutter.rows[index] || backgrounds.gutter.noRow
                readonly property int line: modelData.number
                readonly property string kind: backgrounds.gutter.marks.gaps[line] ? "removed" : ""
                visible: kind.length > 0
                y: modelData.top - height / 2
                width: backgrounds.width
                height: backgrounds.rule
                color: DiffStyle.textColor(kind, gapFill)
            }
        }
        // The boundary after a last line without a line ending has no row of its own;
        // its rule lies on the last row's bottom edge, where the connector bands draw it.
        Fill {
            id: endGapFill
            readonly property int line: backgrounds.gutter.blocks.blockCount + 1
            readonly property string kind: backgrounds.gutter.marks.gaps[line] ? "removed" : ""
            readonly property var lastRow: {
                const rows = backgrounds.gutter.rows
                for (let i = rows.length - 1; i >= 0; --i) {
                    if (rows[i].number === endGapFill.line - 1)
                        return rows[i]
                }
                return null
            }
            visible: kind.length > 0 && lastRow !== null
            y: lastRow ? lastRow.top + lastRow.extent - height / 2 : 0
            width: backgrounds.width
            height: backgrounds.rule
            color: DiffStyle.textColor(kind, endGapFill)
        }
    }
    Item {
        objectName: backgrounds.objectName + "CurrentConflict"
        anchors.fill: parent
        Repeater {
            model: backgrounds.gutter.rowSlots
            delegate: Fill {
                required property int index
                readonly property var mark: backgrounds.gutter.currentConflictMark(
                    backgrounds.gutter.rows[index] || backgrounds.gutter.noRow)
                readonly property int line: mark ? mark.line : 0
                visible: !!mark
                y: mark ? mark.top : 0
                width: backgrounds.width
                height: mark ? mark.height : 0
                color: backgrounds.gutter.currentConflictColor
                opacity: DiffStyle.currentConflictTint
            }
        }
    }
    Item {
        objectName: backgrounds.objectName + "Current"
        anchors.fill: parent
        Repeater {
            model: backgrounds.gutter.rowSlots
            delegate: Fill {
                required property int index
                readonly property var modelData: backgrounds.gutter.rows[index] || backgrounds.gutter.noRow
                readonly property int line: modelData.number
                readonly property bool gap: paneMarks.gap(backgrounds.current, line)
                visible: gap || paneMarks.contains(backgrounds.current, line)
                y: gap ? modelData.top - height / 2 : modelData.top
                width: backgrounds.width
                height: gap ? backgrounds.rule * 2 : modelData.extent
                color: Kirigami.Theme.highlightColor
                opacity: 0.3
            }
        }
    }
}

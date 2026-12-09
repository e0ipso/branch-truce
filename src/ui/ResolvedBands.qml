// The resolved band of each decided conflict, on the first row of its Result range: a label
// that says how the conflict was resolved, Change, which shows the conflict's four actions
// again, and Undo while that conflict's last decision is the newest history entry. The range
// keeps the fill of its outcome from LineBackgrounds; this layer adds the label and controls
// at the trailing edge of the text in view and takes no row of its own. On a folded row that
// also carries an open conflict's actions, the band sits before those actions. When the row
// in view is too narrow for the whole band, the actions Change shows lose their text, and
// then the label is elided, so that Change and Undo stay in view. When even a band with its
// shortest label and those actions without text does not fit before the open actions, the
// band moves to the first row under them that has no open actions and no band of its own,
// over that row's text as the actions are over theirs. The layer sits in the pane's Flickable
// over the text, takes its rows from the pane's gutter and scrolls with the text.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import org.kde.kirigami as Kirigami

Item {
    id: bands
    required property LineGutter gutter
    // The decided sections by row line; see ComparisonPresentation::resultSections.
    property var decisions: ({})
    // The source names from the pane headers.
    property string leftName: ""
    property string rightName: ""
    // Whether the bands offer Change and Undo; the label always shows.
    property bool offerActions: false
    // Whether the file takes choices now: it can be edited and no input is composing.
    property bool choosing: false
    // Whether the shared history can undo now.
    property bool canUndo: false
    // The width the vertical scroll bar covers at the trailing edge of the view.
    property real trailingInset: 0
    // The open conflicts' actions on the same rows, which a band keeps clear of.
    property ConflictActionRows actionRows: null
    signal chosen(target: string, action: int)
    signal focused(target: string, active: bool)
    signal undoRequested()
    z: 2
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false

    function outcomeLabel(decision: var): string {
        switch (decision.outcome) {
        case "left": return qsTr("Resolved: %1").arg(bands.leftName)
        case "right": return qsTr("Resolved: %1").arg(bands.rightName)
        case "both":
            return decision.rightFirst ? qsTr("Both: %1, then %2").arg(bands.rightName).arg(bands.leftName)
                : qsTr("Both: %1, then %2").arg(bands.leftName).arg(bands.rightName)
        case "edited": return qsTr("Edited")
        default: return qsTr("Neither side kept")
        }
    }

    Item {
        objectName: bands.objectName + "Rows"
        anchors.fill: parent
        Repeater {
            model: bands.gutter.rowSlots
            delegate: Loader {
                id: slot
                required property int index
                readonly property var modelData: bands.gutter.rows[index] || bands.gutter.noRow
                readonly property int line: modelData.number
                readonly property var decision: bands.decisions[line] || null
                // The width the actions on this row take, with the gap before them.
                readonly property real actionsWidth: {
                    const taken = bands.actionRows ? bands.actionRows.widthAt(index) : 0
                    return taken > 0 ? taken + Kirigami.Units.largeSpacing : 0
                }
                readonly property real trailingEdge: bands.gutter.viewport.contentX
                    + bands.gutter.viewport.width - bands.trailingInset - Kirigami.Units.smallSpacing
                readonly property real leadingEdge: bands.gutter.x + bands.gutter.width
                // The width of the band with its shortest label; the band sets it.
                property real minimumWidth: 0
                // Whether the band moves under the row because it does not fit before its actions.
                readonly property bool under: actionsWidth > 0
                    && trailingEdge - actionsWidth - leadingEdge < minimumWidth
                // The top of the band's row: its own row, or when it moves under, the first row
                // under its own with no open actions and no band, so that it covers neither, or
                // the row after the last one.
                readonly property real bandTop: {
                    if (!under) return modelData.top
                    const rows = bands.gutter.rows
                    let next = index + 1
                    for (; next < rows.length; ++next) {
                        const taken = bands.decisions[rows[next].number]
                        if (!(taken && taken.outcome) && !(bands.actionRows && bands.actionRows.widthAt(next) > 0))
                            return rows[next].top
                    }
                    const last = rows[rows.length - 1] || modelData
                    return last.top + last.height
                }
                // The actions the band keeps clear of on its own row.
                readonly property real besideWidth: under ? 0 : actionsWidth
                // The width the band can take between the gutter and any open actions.
                readonly property real room: trailingEdge - besideWidth - leadingEdge
                active: !!decision && !!decision.outcome
                visible: active
                y: bandTop
                x: Math.max(leadingEdge, trailingEdge - besideWidth - width)
                sourceComponent: Row {
                    id: band
                    readonly property var decision: slot.decision
                    readonly property string section: decision.section || ""
                    readonly property string label: bands.outcomeLabel(decision)
                    readonly property real rowHeight: slot.modelData.height
                    // The width of the controls after the label, with the gaps before them.
                    readonly property real controlsWidth: {
                        let taken = 0
                        for (const control of [change, changeActions, undo])
                            if (control.visible) taken += control.width + band.spacing
                        return taken
                    }
                    // The width of Change and Undo, with the gaps before them.
                    readonly property real buttonsWidth: (change.visible ? change.width + band.spacing : 0)
                        + (undo.visible ? undo.width + band.spacing : 0)
                    // The actions Change shows, and their width with the gap before them, with their
                    // text and with their icons only.
                    readonly property ConflictActions changed: changeActions.visible
                        ? changeActions.item as ConflictActions : null
                    readonly property real changedWide: changed ? changed.wideWidth + band.spacing : 0
                    readonly property real changedCompact: changed ? changed.compactWidth + band.spacing : 0
                    // Whether the actions Change shows lose their text: the band with its whole
                    // label and their text has no room.
                    readonly property bool compactChanged: outcome.implicitWidth + Kirigami.Units.smallSpacing * 2
                        + band.buttonsWidth + band.changedWide > slot.room
                    // The shortest the label gets before the band moves or runs past the edge.
                    readonly property real shortestLabel: Math.min(outcome.implicitWidth, Kirigami.Units.gridUnit * 2)
                    // The label's width: its whole text when the row has room, else elided.
                    readonly property real labelWidth: Math.min(outcome.implicitWidth, Math.max(band.shortestLabel,
                        slot.room - band.controlsWidth - Kirigami.Units.smallSpacing * 2))
                    spacing: Kirigami.Units.smallSpacing
                    Binding {
                        target: slot
                        property: "minimumWidth"
                        value: band.shortestLabel + Kirigami.Units.smallSpacing * 2 + band.buttonsWidth
                            + band.changedCompact
                    }
                    Rectangle {
                        objectName: "resultResolved-" + band.section
                        width: band.labelWidth + Kirigami.Units.smallSpacing * 2
                        height: band.rowHeight
                        radius: Kirigami.Units.cornerRadius
                        color: Kirigami.Theme.backgroundColor
                        border.width: 1
                        border.color: DiffStyle.textColor(band.decision.state || "", outcome)
                        Accessible.role: Accessible.StaticText
                        Accessible.name: outcome.text
                        Accessible.description: band.decision.label || ""
                        PlainLabel {
                            id: outcome
                            objectName: "resultResolvedLabel-" + band.section
                            anchors.centerIn: parent
                            width: band.labelWidth
                            text: band.label
                            font.weight: Font.DemiBold
                            color: DiffStyle.textColor(band.decision.state || "", outcome)
                        }
                    }
                    ToolButton {
                        id: change
                        objectName: "resultChange-" + band.section
                        visible: bands.offerActions
                        height: band.rowHeight
                        topPadding: 0
                        bottomPadding: 0
                        flat: false
                        checkable: true
                        focusPolicy: Qt.StrongFocus
                        display: AbstractButton.TextOnly
                        text: qsTr("Change")
                        enabled: bands.choosing && !!band.decision.conflict
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Change: %1").arg(band.label)
                        ToolTip.text: qsTr("Show this conflict's actions again")
                        ToolTip.visible: hovered
                        ToolTip.delay: Kirigami.Units.toolTipDelay
                        onEnabledChanged: if (!enabled) checked = false
                        onActiveFocusChanged: bands.focused(band.decision.conflict
                            ? band.decision.conflict.left || band.decision.conflict.right || "" : "", activeFocus)
                    }
                    Loader {
                        id: changeActions
                        active: change.visible && change.checked && !!band.decision.conflict
                        visible: active
                        sourceComponent: ConflictActions {
                            conflict: band.decision.conflict
                            rowHeight: band.rowHeight
                            choosing: bands.choosing
                            compact: band.compactChanged
                            onChosen: (target, action) => {
                                change.checked = false
                                bands.chosen(target, action)
                            }
                            onFocused: (target, active) => bands.focused(target, active)
                        }
                    }
                    ToolButton {
                        id: undo
                        objectName: "resultUndo-" + band.section
                        visible: bands.offerActions && !!band.decision.undo
                        height: band.rowHeight
                        topPadding: 0
                        bottomPadding: 0
                        flat: false
                        focusPolicy: Qt.StrongFocus
                        display: AbstractButton.IconOnly
                        icon.name: "edit-undo"
                        icon.width: Math.min(Kirigami.Units.iconSizes.small, band.rowHeight)
                        icon.height: Math.min(Kirigami.Units.iconSizes.small, band.rowHeight)
                        text: qsTr("Undo")
                        enabled: bands.canUndo
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Undo: %1").arg(band.label)
                        ToolTip.text: qsTr("Undo this conflict's last decision")
                        ToolTip.visible: hovered
                        ToolTip.delay: Kirigami.Units.toolTipDelay
                        onClicked: bands.undoRequested()
                    }
                }
            }
        }
    }
}

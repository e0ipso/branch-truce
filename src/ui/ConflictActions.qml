// The Result actions of one unresolved conflict: Use left, Use right, Both in either order,
// and Edit. Each action asks the owner to preview it through chosen(target, action), the
// one path every conflict action takes. Edit's preview places the cursor in the conflict.
// When the row in view has no room for the actions' text, the owner sets compact and the
// buttons show their icons only, keeping their names in tooltips and accessible names.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Controls
import org.kde.kirigami as Kirigami

Row {
    id: actions
    // {section, label, left, right, useLeft, useRight, both, edit}; see
    // ComparisonPresentation::conflicts.
    required property var conflict
    required property real rowHeight
    // Whether the file takes choices now: it can be edited and no input is composing.
    required property bool choosing
    signal chosen(target: string, action: int)
    // A control of the conflict gained or lost focus, for its scope's highlight.
    signal focused(target: string, active: bool)
    readonly property string label: conflict.label || ""
    readonly property string highlightTarget: conflict.left || conflict.right || ""
    readonly property real iconSize: Math.min(Kirigami.Units.iconSizes.small, rowHeight)
    // Whether the buttons show their icons only.
    property bool compact: false
    // A compact folded row can name the action in the space beside its icons.
    // Keep the side explicit even when the branch names match or are elided.
    property string leftName
    property string rightName
    readonly property string pointerHint: hint(true)
    readonly property string focusHint: hint(false)
    function hint(pointer: bool): string {
        if (!compact || !visible) return ""
        if (pointer ? useLeft.hovered : useLeft.visualFocus)
            return qsTr("Use left · %1").arg(leftName)
        if (pointer ? useRight.hovered : useRight.visualFocus)
            return qsTr("Use right · %1").arg(rightName)
        if (pointer ? both.hovered : both.visualFocus)
            return qsTr("Choose order…")
        if (pointer ? edit.hovered : edit.visualFocus)
            return qsTr("Edit in Result")
        return ""
    }
    // The width of the four buttons with their text and with their icons only. Hidden copies
    // measure both, so compact does not change the widths the owner sets it by.
    readonly property real wideWidth: useLeft.wideWidth + useRight.wideWidth + both.wideWidth
        + edit.wideWidth + spacing * 3
    readonly property real compactWidth: useLeft.compactWidth + useRight.compactWidth
        + both.compactWidth + edit.compactWidth + spacing * 3
    spacing: Kirigami.Units.smallSpacing

    // A hidden copy of an action button that measures it in one display. A hidden item
    // takes no place in the row and no part in focus or accessibility.
    component Measure: ToolButton {
        required property ToolButton original
        visible: false
        topPadding: 0
        bottomPadding: 0
        flat: false
        text: original.text
        icon.name: original.icon.name
        icon.width: actions.iconSize
        icon.height: actions.iconSize
        Accessible.role: original.Accessible.role
    }

    // A small framed native button within one row. Its accessible name joins the
    // action and the conflict's scopes.
    component ActionButton: ToolButton {
        id: actionButton
        height: actions.rowHeight
        topPadding: 0
        bottomPadding: 0
        flat: false
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        display: actions.compact ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
        readonly property real wideWidth: wide.implicitWidth
        readonly property real compactWidth: narrow.implicitWidth
        icon.width: actions.iconSize
        icon.height: actions.iconSize
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("%1: %2").arg(actionButton.text).arg(actions.label)
        ToolTip.text: Accessible.name
        ToolTip.visible: hovered
        ToolTip.delay: Kirigami.Units.toolTipDelay
        onActiveFocusChanged: actions.focused(actions.highlightTarget, activeFocus)
        Measure {
            id: wide
            original: actionButton
            display: AbstractButton.TextBesideIcon
        }
        Measure {
            id: narrow
            original: actionButton
            display: AbstractButton.IconOnly
        }
    }
    ActionButton {
        id: useLeft
        icon.color: DiffStyle.sideColor(true, actions)
        objectName: "resultUseLeft-" + actions.conflict.left
        text: qsTr("Use left")
        icon.name: "arrow-right"
        enabled: actions.choosing && !!actions.conflict.useLeft
        onClicked: actions.chosen(actions.conflict.left, ChoicePreviewFlow.ResolveUsingSide)
    }
    ActionButton {
        id: useRight
        icon.color: DiffStyle.sideColor(false, actions)
        objectName: "resultUseRight-" + actions.conflict.right
        text: qsTr("Use right")
        icon.name: "arrow-left"
        enabled: actions.choosing && !!actions.conflict.useRight
        onClicked: actions.chosen(actions.conflict.right, ChoicePreviewFlow.ResolveUsingSide)
    }
    ActionButton {
        id: both
        objectName: "resultBoth-" + actions.conflict.left
        text: qsTr("Both")
        icon.name: "merge"
        enabled: actions.choosing && !!actions.conflict.both
        down: pressed || bothMenu.visible
        Accessible.role: Accessible.ButtonMenu
        ToolTip.visible: hovered && !bothMenu.visible
        onClicked: bothMenu.popup(both, 0, both.height)
        Menu {
            id: bothMenu
            MenuItem {
                objectName: "resultBothLeftFirst-" + actions.conflict.left
                text: qsTr("Left first")
                enabled: actions.choosing
                onTriggered: actions.chosen(actions.conflict.left, ChoicePreviewFlow.CombineLeftFirst)
            }
            MenuItem {
                objectName: "resultBothRightFirst-" + actions.conflict.left
                text: qsTr("Right first")
                enabled: actions.choosing
                onTriggered: actions.chosen(actions.conflict.left, ChoicePreviewFlow.CombineRightFirst)
            }
        }
    }
    ActionButton {
        id: edit
        objectName: "resultEdit-" + actions.conflict.edit
        text: qsTr("Edit")
        icon.name: "document-edit"
        enabled: actions.choosing && !!actions.conflict.edit
        onClicked: actions.chosen(actions.conflict.edit, ChoicePreviewFlow.Edit)
    }
}

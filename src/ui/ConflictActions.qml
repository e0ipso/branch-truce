// The Result actions of one unresolved conflict: Use left, Use right, Both in either order,
// and Edit. Each action asks the owner to preview it through chosen(target, action), the
// one path every conflict action takes. Edit's preview places the cursor in the conflict.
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
    spacing: Kirigami.Units.smallSpacing

    // A small framed native button within one row. Its accessible name joins the
    // action and the conflict's scopes.
    component ActionButton: ToolButton {
        id: actionButton
        height: actions.rowHeight
        topPadding: 0
        bottomPadding: 0
        flat: false
        focusPolicy: Qt.StrongFocus
        display: AbstractButton.TextBesideIcon
        icon.width: actions.iconSize
        icon.height: actions.iconSize
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("%1: %2").arg(actionButton.text).arg(actions.label)
        ToolTip.text: Accessible.name
        ToolTip.visible: hovered
        ToolTip.delay: Kirigami.Units.toolTipDelay
        onActiveFocusChanged: actions.focused(actions.highlightTarget, activeFocus)
    }
    ActionButton {
        objectName: "resultUseLeft-" + actions.conflict.left
        text: qsTr("Use left")
        icon.name: "arrow-right"
        enabled: actions.choosing && !!actions.conflict.useLeft
        onClicked: actions.chosen(actions.conflict.left, ChoicePreviewFlow.ResolveUsingSide)
    }
    ActionButton {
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
        objectName: "resultEdit-" + actions.conflict.edit
        text: qsTr("Edit")
        icon.name: "document-edit"
        enabled: actions.choosing && !!actions.conflict.edit
        onClicked: actions.chosen(actions.conflict.edit, ChoicePreviewFlow.Edit)
    }
}

// The actions of one unresolved conflict over its range in a source pane: "Use this side"
// and "Both", a menu with "Left first" and "Right first". They sit on the range's first row
// in view, at the pane edge that faces the result. They show while the pointer is on the
// range or on them, or while one of them has focus. Each action sends chosen(target, action),
// the one path that every conflict action takes. A resolved conflict shows no actions. Line
// Accept and Ignore stay in the range's context menu.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Controls
import org.kde.kirigami as Kirigami

Row {
    id: actions
    // {line, end, choice, extras}: the range's scope and its precise line scopes.
    required property comparisonRow modelData
    required property ComparisonPresentation presentation
    required property real rowHeight
    // Whether the file takes choices now: it can be edited and no input is composing.
    required property bool choosing
    // Whether the pane edge that faces the result is the right edge.
    property bool facesRight: true
    // Whether the pointer is on the range in the source text.
    property bool rangeHovered: false
    // Whether the buttons show their icons only. Their text stays in the tooltips and
    // accessible names.
    property bool compact: false
    property TextArea contextEditor: null
    signal chosen(target: string, action: int)
    // The pointer is on the actions, for the range's highlight; an empty target when it leaves.
    signal hovered(target: string)
    // An action gained or lost focus, or the Both menu opened or closed, for the range's highlight.
    signal focused(target: string, active: bool)
    readonly property comparisonContribution choice: modelData.choice
    // {section, label, left, right, useLeft, useRight, both, edit, decided, open}; see
    // ComparisonPresentation::conflicts.
    readonly property var conflict: presentation.conflicts[choice.section] || ({})
    // Whether a side of the conflict is undecided.
    readonly property bool open: !!conflict.open
    readonly property bool leftSide: choice.side === "stage2"
    // This side's section scope, which "Use this side" and "Both" act on.
    readonly property string sideScope: (leftSide ? conflict.left : conflict.right) || ""
    readonly property string sideLabel: choice.scope === "section" ? choice.label : conflict.label || ""
    readonly property bool actionFocused: useSide.activeFocus || both.activeFocus || bothMenu.visible
    readonly property bool revealed: open && (rangeHovered || rowHover.hovered || actionFocused)
    readonly property real iconSize: Math.min(Kirigami.Units.iconSizes.small, rowHeight)
    // The width of the two buttons with their text. Hidden copies measure it, so compact does
    // not change the width that the owner sets compact from.
    readonly property real wideWidth: useSide.wideWidth + both.wideWidth + spacing
    // Opacity keeps the buttons in the native Tab path, so focus shows them before use.
    opacity: revealed ? 1 : 0
    spacing: Kirigami.Units.smallSpacing
    // Hidden actions let the pointer and touch reach the source text below them.
    containmentMask: QtObject {
        function contains(position: point): bool {
            return actions.revealed && position.x >= 0 && position.y >= 0 && position.x < actions.width
                && position.y < actions.height
        }
    }
    // Keeps the actions shown while the pointer moves from the source text onto them.
    HoverHandler {
        id: rowHover
        onHoveredChanged: actions.hovered(hovered ? actions.choice.id : "")
    }
    onActionFocusedChanged: focused(choice.id, actionFocused)
    onOpenChanged: if (!open) {
        bothMenu.close()
        hovered("")
        focused(choice.id, false)
    }
    Component.onDestruction: {
        hovered("")
        focused(choice.id, false)
    }
    function choose(target: string, action: int): void {
        bothMenu.close()
        if (contextEditor)
            contextEditor.forceActiveFocus(Qt.OtherFocusReason)
        chosen(target, action)
    }

    // A hidden copy of an action button that measures it with its text. A hidden item takes
    // no place in the row and no part in focus or accessibility.
    component Measure: ToolButton {
        required property ToolButton original
        visible: false
        topPadding: 0
        bottomPadding: 0
        flat: false
        display: AbstractButton.TextBesideIcon
        text: original.text
        icon.name: original.icon.name
        icon.width: actions.iconSize
        icon.height: actions.iconSize
        Accessible.role: original.Accessible.role
    }

    // A small framed native button within one row, like the conflict's Result actions. Its
    // accessible name and tooltip join the action and the scope it acts on.
    component ActionButton: ToolButton {
        id: actionButton
        property string scopeLabel: ""
        readonly property real wideWidth: wide.implicitWidth
        height: actions.rowHeight
        topPadding: 0
        bottomPadding: 0
        flat: false
        focusPolicy: Qt.StrongFocus
        display: actions.compact ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
        icon.width: actions.iconSize
        icon.height: actions.iconSize
        // Hidden buttons let the pointer and touch reach the source text below them.
        containmentMask: QtObject {
            function contains(position: point): bool {
                return actions.revealed && position.x >= 0 && position.y >= 0
                    && position.x < actionButton.width && position.y < actionButton.height
            }
        }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("%1: %2").arg(actionButton.text).arg(actionButton.scopeLabel)
        ToolTip.text: Accessible.name
        ToolTip.visible: hovered
        ToolTip.delay: Kirigami.Units.toolTipDelay
        Measure {
            id: wide
            original: actionButton
        }
    }
    ActionButton {
        id: useSide
        icon.color: DiffStyle.sideColor(actions.leftSide, actions)
        objectName: "sourceUseSide-" + actions.choice.id
        text: qsTr("Use this side")
        scopeLabel: actions.sideLabel
        icon.name: actions.facesRight ? "arrow-right" : "arrow-left"
        enabled: actions.choosing && !!(actions.leftSide ? actions.conflict.useLeft : actions.conflict.useRight)
        onClicked: actions.choose(actions.sideScope, ChoicePreviewFlow.ResolveUsingSide)
    }
    ActionButton {
        id: both
        objectName: "sourceBoth-" + actions.choice.id
        text: qsTr("Both")
        scopeLabel: actions.conflict.label || ""
        icon.name: "merge"
        enabled: actions.choosing && !!actions.conflict.both
        down: pressed || bothMenu.visible
        Accessible.role: Accessible.ButtonMenu
        ToolTip.visible: hovered && !bothMenu.visible
        onClicked: bothMenu.popup(both, 0, both.height)
        Menu {
            id: bothMenu
            MenuItem {
                objectName: "sourceBothLeftFirst-" + actions.choice.id
                text: qsTr("Left first")
                enabled: actions.choosing
                onTriggered: actions.choose(actions.sideScope, ChoicePreviewFlow.CombineLeftFirst)
            }
            MenuItem {
                objectName: "sourceBothRightFirst-" + actions.choice.id
                text: qsTr("Right first")
                enabled: actions.choosing
                onTriggered: actions.choose(actions.sideScope, ChoicePreviewFlow.CombineRightFirst)
            }
        }
    }
}

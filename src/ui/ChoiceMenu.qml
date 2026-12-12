// The context menu of one source range: Accept and Ignore for each line of the range, then
// the actions of its conflict. This menu opens from the source text's own context-menu
// gestures. Line Accept and Ignore are only here; the hover actions over the range
// (SourceConflictActions) offer only the conflict's "Use this side" and "Both".
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Controls

Item {
    id: choiceMenu
    // {line, choice, extras}: the range's section and all its precise line scopes.
    // Each is a scoped choice with its region's undecided flag.
    required property comparisonRow modelData
    required property ComparisonPresentation presentation
    // Whether the file takes choices now: it can be edited and no input is composing.
    required property bool choosing
    property TextArea contextEditor: null
    property EditActions edits: null
    // A choice of action for a scope; the owner previews it.
    signal chosen(target: string, action: int)
    // The menu opened or closed, for the range's highlight.
    signal focused(target: string, active: bool)
    readonly property comparisonContribution choice: modelData.choice
    readonly property string menuLabel: qsTr("Choices for %1").arg(choice.label)
    // The menu entries: each line's Accept and Ignore, then the conflict's actions.
    // Built only while the menu is open, from the current presentation.
    readonly property var entries: entryMenu.visible ? listEntries() : []
    function listEntries(): var {
        const list = []
        const lines = (choice.scope === "line" ? [choice] : []).concat(modelData.extras || [])
        for (let i = 0; i < lines.length; ++i) {
            const line = lines[i]
            list.push({name: "choiceAccept-" + line.id, target: line.id, action: ChoicePreviewFlow.Accept,
                enabled: !!line.available, text: qsTr("Accept %1").arg(line.label),
                icon: line.side === "stage2" ? "arrow-right" : "arrow-left"})
            list.push({name: "choiceIgnore-" + line.id, target: line.id, action: ChoicePreviewFlow.Ignore,
                enabled: !!line.available, text: qsTr("Ignore %1").arg(line.label), icon: "dialog-cancel"})
        }
        const conflict = presentation.conflicts[choice.section]
        if (!conflict)
            return list
        list.push({name: "choiceUseLeft-" + conflict.left, target: conflict.left,
            action: ChoicePreviewFlow.ResolveUsingSide, enabled: !!conflict.useLeft, text: qsTr("Use left"),
            icon: "arrow-right"})
        list.push({name: "choiceUseRight-" + conflict.right, target: conflict.right,
            action: ChoicePreviewFlow.ResolveUsingSide, enabled: !!conflict.useRight, text: qsTr("Use right"),
            icon: "arrow-left"})
        list.push({name: "choiceBothLeftFirst-" + choice.id, target: choice.id,
            action: ChoicePreviewFlow.CombineLeftFirst, enabled: !!conflict.both, text: qsTr("Both, left first"),
            icon: "merge"})
        list.push({name: "choiceBothRightFirst-" + choice.id, target: choice.id,
            action: ChoicePreviewFlow.CombineRightFirst, enabled: !!conflict.both, text: qsTr("Both, right first"),
            icon: "merge"})
        list.push({name: "choiceEdit-" + conflict.edit, target: conflict.edit, action: ChoicePreviewFlow.Edit,
            enabled: !!conflict.edit, text: qsTr("Edit"), icon: "document-edit"})
        return list
    }
    // Opens the menu at a point of anchor, the source text, which stays a stable
    // anchor after the range is decided. False when no entry can be chosen.
    function openMenuAt(anchor: Item, x: real, y: real): bool {
        if (!choosing || !anchor || !anchor.visible)
            return false
        if (!listEntries().some(entry => entry.enabled))
            return false
        entryMenu.popup(anchor, x, y)
        return true
    }
    function choose(target: string, action: int): void {
        entryMenu.close()
        if (contextEditor)
            contextEditor.forceActiveFocus(Qt.OtherFocusReason)
        chosen(target, action)
    }
    Component.onDestruction: focused(choice.id, false)

    Menu {
        id: entryMenu
        objectName: "choiceMore-" + choiceMenu.choice.id
        title: choiceMenu.menuLabel
        onVisibleChanged: choiceMenu.focused(choiceMenu.choice.id, visible)
        onAboutToHide: {
            if (choiceMenu.contextEditor)
                choiceMenu.contextEditor.forceActiveFocus(Qt.PopupFocusReason)
        }
        Binding {
            target: entryMenu.contentItem ? entryMenu.contentItem.Accessible : null
            property: "name"
            value: choiceMenu.menuLabel
        }
        MenuItem {
            text: choiceMenu.choice.label
            enabled: false
            Accessible.description: choiceMenu.choice.detail || ""
        }
        MenuItem {
            visible: !!choiceMenu.edits
            action: choiceMenu.edits ? choiceMenu.edits.undo : null
        }
        MenuItem {
            visible: !!choiceMenu.edits
            action: choiceMenu.edits ? choiceMenu.edits.redo : null
        }
        MenuItem {
            text: qsTr("Copy")
            enabled: !!choiceMenu.contextEditor && choiceMenu.contextEditor.selectedText.length > 0
            onTriggered: choiceMenu.contextEditor.copy()
        }
        MenuItem {
            text: qsTr("Select all")
            enabled: !!choiceMenu.contextEditor
            onTriggered: choiceMenu.contextEditor.selectAll()
        }
        // The range choices follow this separator, wherever the items above it end.
        MenuSeparator { id: entriesStart }
        Instantiator {
            // Closed menus need no native delegates when a revision updates.
            model: choiceMenu.entries
            delegate: MenuItem {
                required property var modelData
                objectName: modelData.name
                text: modelData.text
                icon.name: modelData.icon
                enabled: choiceMenu.choosing && modelData.enabled
                onTriggered: choiceMenu.choose(modelData.target, modelData.action)
            }
            onObjectAdded: (index, entry) => {
                let first = 0
                while (first < entryMenu.count && entryMenu.itemAt(first) !== entriesStart)
                    ++first
                entryMenu.insertItem(first + 1 + index, entry as MenuItem)
            }
            onObjectRemoved: (index, entry) => entryMenu.removeItem(entry as MenuItem)
        }
    }
}

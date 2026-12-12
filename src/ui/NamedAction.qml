// A toolbar action whose button keeps an objectName, so tests find it by name and not
// by its text. While the action fits, the toolbar shows this button instead of its own.
// Kirigami also loads it inside overflow menus; there it reports a menu item role and
// dismisses its containing menu after activation, including when it is a toggle.
// iconOnly hides the text here: Kirigami.DisplayHint.IconOnly would make the toolbar show
// its own unnamed icon button instead.
// A command button mirrors its action instead of taking it as its `action`. The toolbar keeps
// its own checkable button on the same action and that button makes the action checkable, so
// a button bound to the action would report a check box to assistive technology and keep the
// checked look of a command that was clicked. Only a toggle binds its action, and is checkable.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import org.kde.kirigami as Kirigami

Kirigami.Action {
    id: namedAction
    required property string controlName
    property string accessibleName: text
    property bool iconOnly: false
    property bool toggle: false
    property bool flat: true
    // A platform standard key, such as StandardKey.Undo, binds the shortcut to its first
    // sequence and the alternate sequences to the rest. -1 binds none.
    property int standardKey: -1
    readonly property var standardSequences: standardKey >= 0 ? StandardKeyBindings.sequences(standardKey) : []
    shortcut: standardSequences.length ? standardSequences[0] : ""
    function ownerMenu(start: Item): Menu {
        let item = start
        while (item) {
            const menu = NamedActionMenu.owner(item) as Menu
            if (menu)
                return menu
            item = item.parent
        }
        return null
    }
    // KDE's overflow Loader is stretched to its menu. Measure the loaded
    // control's intrinsic width instead of feeding that stretched width back.
    function stabilizeMenu(menu: Menu): void {
        const view = menu ? menu.contentItem as ListView : null
        if (!view || !("hasCheckables" in view))
            return
        view.implicitWidth = Qt.binding(function() {
            if (!view.contentItem)
                return 1
            let width = 1
            const children = view.contentItem.children
            for (let i = 0; i < children.length; ++i) {
                const loader = children[i] as Loader
                const measured = loader && loader.item ? loader.item : children[i]
                width = Math.max(width, measured.implicitWidth)
            }
            return width
        })
    }
    readonly property Shortcut alternateBindings: Shortcut {
        sequences: namedAction.standardSequences.slice(1)
        enabled: namedAction.enabled
        onActivated: namedAction.trigger()
    }
    checkable: toggle
    displayComponent: ToolButton {
        id: namedButton
        // Reading every visual parent keeps this binding current when Kirigami moves
        // the Loader into a menu. The menu itself is a QObject, not a visual ancestor.
        readonly property Menu containingMenu: namedAction.ownerMenu(parent)
        onContainingMenuChanged: namedAction.stabilizeMenu(namedButton.containingMenu)
        objectName: namedAction.controlName
        action: namedAction.toggle ? namedAction : null
        text: namedAction.text
        icon.name: namedAction.icon.name
        enabled: namedAction.enabled
        checkable: namedAction.toggle
        flat: namedAction.flat || !!containingMenu
        highlighted: !flat && enabled
        onClicked: {
            const menu = containingMenu
            if (!namedAction.toggle)
                namedAction.trigger()
            if (menu)
                menu.dismiss()
        }
        display: !containingMenu && namedAction.iconOnly ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
        Accessible.role: containingMenu ? Accessible.MenuItem
            : namedAction.toggle ? Accessible.CheckBox : Accessible.Button
        Accessible.name: namedAction.accessibleName
        ToolTip.text: namedAction.tooltip || (display === AbstractButton.IconOnly ? namedAction.text : "")
        ToolTip.visible: hovered && ToolTip.text.length > 0
        ToolTip.delay: Kirigami.Units.toolTipDelay
    }
}

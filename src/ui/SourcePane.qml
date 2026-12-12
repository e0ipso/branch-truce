// One captured source as a read-only pane: its identity header above the text, with line
// numbers, diff colours and whitespace markers. ChoiceLane holds its range context menus and
// the conflict actions that show over the hovered range; the pane reserves no column for them.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: sourcePane
    spacing: 0
    required property string paneName
    required property string paneRole
    required property var source
    property string versionName: ""
    // The source's name in the pane header: its version name, its label or its role.
    readonly property string title: versionName || source.label || paneRole
    // Line marks for the gutter and backgrounds, and the navigation target's line ranges.
    required property var marks
    required property var current
    property var currentConflictRanges: []
    required property real tabStop
    required property bool wrapLines
    required property bool showWhitespace
    // The text never gets shorter than this; on a short window the page scrolls instead.
    required property real minimumTextHeight
    property alias editor: sourceText
    property alias viewport: sourceViewport
    property alias blocks: sourceBlocks
    // The hovered line, or -1, and the pointer's document y in the text, from the text's
    // own hover observer. Overlays read these instead of adding a hover handler of their own.
    readonly property int hoveredLine: textHover.line
    readonly property real hoveredY: textHover.documentY
    // The width the vertical scroll bar takes at the trailing edge of the viewport, or 0.
    readonly property real verticalScrollBarWidth: sourceBar.visible ? sourceBar.width : 0
    property EditActions edits: null
    // A comparison pane overrides this method to offer its source-range menu. request is
    // {y}, a pointer's document y in the text, or {position}, the keyboard cursor's position.
    function openChoicesAt(request: var, x: real, y: real): bool {
        return false
    }
    // Full identities remain available in the tooltips and accessibility descriptions.
    readonly property string commitId: sourcePane.source.commitId || ""
    readonly property string fullIdentity: qsTr("Verified commit: %1\nCaptured blob: %2")
        .arg(sourcePane.commitId || qsTr("unavailable"))
        .arg(sourcePane.source.objectId || qsTr("unavailable"))
    readonly property string displayIdentity: (sourcePane.source.shortCommitId || "").length > 0
        ? qsTr("%1: %2").arg(sourcePane.source.label || qsTr("Source identity unavailable"))
            .arg(sourcePane.source.shortCommitId)
        : (sourcePane.source.label || qsTr("Source identity unavailable"))
    // byUser is set while the user scrolls the pane: dragging, flicking or the wheel, its
    // scroll bar, or keyboard focus in its text.
    // The hovered line, or -1 when the pointer leaves, and the pointer's document y in the
    // text, as in openChoicesAt's pointer request, so an empty range's rule can be reached.
    signal lineHovered(int line, real y)
    signal scrolled(bool byUser)
    signal editorCompleted()
    PaneHeader {
        pane: sourcePane.paneName
        Layout.fillWidth: true
        titleName: sourcePane.paneName + "Label"
        title: sourcePane.title
        identityName: sourcePane.paneName + "Identity"
        identity: sourcePane.versionName.length > 0
            ? qsTr("%1 · %2").arg(sourcePane.source.label || sourcePane.paneRole)
                .arg(sourcePane.source.shortCommitId || qsTr("Commit unavailable"))
            : sourcePane.source.shortCommitId || qsTr("Commit unavailable")
        identityRole: sourcePane.versionName.length > 0
            ? sourcePane.source.label || sourcePane.paneRole : ""
        identityHash: sourcePane.source.shortCommitId || ""
        description: sourcePane.fullIdentity
    }
    ContextMenuHost {
        id: sourceSurface
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: sourcePane.minimumTextHeight
        Kirigami.Theme.colorSet: Kirigami.Theme.View
        Kirigami.Theme.inherit: false
        editor: sourceText
        onPointerMenuRequested: position => sourceText.openContextMenu(
            {y: position.y - sourceText.topPadding}, position.x, position.y)
        onKeyboardMenuRequested: {
            const rect = sourceText.cursorRectangle
            sourceText.openContextMenu({position: sourceText.cursorPosition}, rect.x, rect.y + rect.height)
        }
        Rectangle {
            anchors.fill: parent
            color: Kirigami.Theme.backgroundColor
        }
        Flickable {
            id: sourceViewport
            objectName: sourcePane.paneName + "Viewport"
            // TextArea.flickable moves the text's background into this Flickable, out of the
            // TextArea's View colour set; give the Flickable the same set as the gutter.
            Kirigami.Theme.colorSet: Kirigami.Theme.View
            Kirigami.Theme.inherit: false
            anchors.fill: parent
            // Only genuine unwrapped overflow reserves a native scrollbar row.
            anchors.bottomMargin: sourceHorizontal.visible ? sourceHorizontal.height : 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.horizontal: ScrollBar {
                id: sourceHorizontal
                objectName: sourcePane.paneName + "HorizontalScrollBar"
                parent: sourceViewport.parent
                anchors.left: sourceViewport.left
                anchors.right: sourceViewport.right
                anchors.bottom: parent.bottom
                height: implicitHeight
                policy: sourcePane.wrapLines ? ScrollBar.AlwaysOff : ScrollBar.AsNeeded
                Accessible.name: qsTr("%1 horizontal scroll").arg(sourcePane.paneRole)
            }
            ScrollBar.vertical: ScrollBar {
                id: sourceBar
                objectName: sourcePane.paneName + "VerticalScrollBar"
            }
            // A handler declared in a Flickable reports positions in its content, so the pointer's
            // scene position is mapped into the text instead. That position stays right while
            // the text scrolls under a pointer that does not move.
            HoverHandler {
                id: textHover
                property int line: -1
                property real documentY: 0
                function updateLine(): void {
                    documentY = sourceText.mapFromItem(null, point.scenePosition).y - sourceText.topPadding
                    line = hovered ? Math.floor(sourceBlocks.lineAtY(documentY)) : -1
                    sourcePane.lineHovered(line, documentY)
                }
                onHoveredChanged: updateLine()
                onPointChanged: if (hovered) updateLine()
            }
            onContentYChanged: {
                if (textHover.hovered)
                    textHover.updateLine()
                sourcePane.scrolled(moving || !!sourceBar && sourceBar.pressed || sourceText.activeFocus)
            }
            Connections {
                target: sourceBlocks
                function onLayoutChanged(): void {
                    if (textHover.hovered)
                        textHover.updateLine()
                }
            }
            TextArea.flickable: TextArea {
                id: sourceText
                objectName: sourcePane.paneName + "Text"
                text: sourcePane.source.text || ""
                readOnly: true
                selectByMouse: true
                selectByKeyboard: true
                persistentSelection: true
                textFormat: TextEdit.PlainText
                font: Kirigami.Theme.fixedWidthFont
                // Keep the style's own focus indication, but let the flat View
                // fill supply the idle background rather than an input frame.
                Binding {
                    target: sourceText.background
                    property: "visible"
                    value: sourceText.activeFocus
                }
                // Read by the C++ word-difference decoration: this pane, the line kinds its
                // backgrounds draw, and the text colours of those kinds' theme roles.
                readonly property var wordDifferenceStyle: ({
                    pane: sourcePane.paneName,
                    lines: sourcePane.marks.lines,
                    positive: Kirigami.Theme.positiveTextColor,
                    negative: Kirigami.Theme.negativeTextColor,
                    neutral: Kirigami.Theme.neutralTextColor,
                    disabled: Kirigami.Theme.disabledTextColor
                })
                tabStopDistance: sourcePane.tabStop
                leftPadding: sourceGutter.width + Kirigami.Units.largeSpacing
                rightPadding: Kirigami.Units.smallSpacing
                topPadding: Kirigami.Units.smallSpacing
                bottomPadding: Kirigami.Units.smallSpacing
                // The native input background's minimum width is not text overflow.
                // TextArea.flickable also uses this implicit width for its content.
                implicitWidth: contentWidth + leftPadding + rightPadding
                width: sourcePane.wrapLines ? sourceViewport.width
                    : Math.max(sourceViewport.width, implicitWidth)
                wrapMode: sourcePane.wrapLines ? TextEdit.Wrap : TextEdit.NoWrap
                // Place against the new document's native spacing, before a
                // deferred formatter can move the source cursor's viewport.
                onTextChanged: sourceBlocks.flushSpacing()
                Accessible.name: qsTr("%1 · %2").arg(sourcePane.paneRole).arg(sourcePane.displayIdentity)
                function openContextMenu(request: var, x: real, y: real): void {
                    sourceText.forceActiveFocus(Qt.PopupFocusReason)
                    if (sourcePane.openChoicesAt(request, x, y))
                        return
                    sourceMenu.popup(sourceText, x, y)
                }
                TapHandler {
                    id: touchContext
                    acceptedButtons: Qt.LeftButton
                    acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Stylus
                    onLongPressed: sourceText.openContextMenu(
                        {y: touchContext.point.position.y - sourceText.topPadding},
                        touchContext.point.position.x, touchContext.point.position.y)
                }
                Menu {
                    id: sourceMenu
                    objectName: sourcePane.paneName + "ContextMenu"
                    onAboutToHide: sourceText.forceActiveFocus(Qt.PopupFocusReason)
                    MenuItem {
                        visible: !!sourcePane.edits
                        action: sourcePane.edits ? sourcePane.edits.undo : null
                    }
                    MenuItem {
                        visible: !!sourcePane.edits
                        action: sourcePane.edits ? sourcePane.edits.redo : null
                    }
                    MenuItem {
                        text: qsTr("Copy")
                        enabled: sourceText.selectedText.length > 0
                        onTriggered: sourceText.copy()
                    }
                    MenuItem {
                        text: qsTr("Select all")
                        onTriggered: sourceText.selectAll()
                    }
                }
                Component.onCompleted: sourcePane.editorCompleted()
            }
            LineGutter {
                id: sourceGutter
                objectName: sourcePane.paneName + "Gutter"
                x: sourceViewport.contentX
                width: implicitWidth
                height: Math.max(sourceText.height, sourceViewport.height)
                editor: sourceText
                blocks: sourceBlocks
                viewport: sourceViewport
                marks: sourcePane.marks
                currentConflictRanges: sourcePane.currentConflictRanges
                // Compose the fill here so LineGutter does not depend on a
                // component whose gutter property is itself typed LineGutter.
                // Keep it above the opaque cover and below numbers and glyphs.
                LineBackgrounds {
                    objectName: sourcePane.paneName + "GutterBackgrounds"
                    anchors.fill: parent
                    gutter: sourceGutter
                    current: sourcePane.current
                    z: -0.5
                }
            }
            LineBackgrounds {
                objectName: sourcePane.paneName + "Backgrounds"
                width: Math.max(sourceText.width, sourceViewport.width)
                height: sourceGutter.height
                gutter: sourceGutter
                current: sourcePane.current
            }
        }
        WhitespaceMarkers {
            objectName: sourcePane.paneName + "Whitespace"
            anchors.fill: sourceViewport
            anchors.leftMargin: sourceGutter.width
            editor: sourceText
            viewport: sourceViewport
            blocks: sourceBlocks
            active: sourcePane.showWhitespace
        }
    }
    CodeRows {
        id: sourceBlocks
        document: sourceText.textDocument
    }
}

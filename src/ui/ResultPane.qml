// The editable result as a pane: its header above the text, with line numbers and
// one state glyph, inspectable provenance and decisions, diff colours, whitespace
// markers, folded conflict-marker blocks as rows, each unresolved conflict's actions and
// each resolved conflict's band.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: resultPane
    spacing: 0
    required property ResultEditorAdapter editorAdapter
    required property EditActions edits
    // Line marks for the gutter and backgrounds, and the navigation target's line ranges.
    required property var marks
    required property var current
    required property var currentConflictRanges
    // The folded conflict-marker blocks: hidden for the blocks, rows for the gutter and rows.
    required property var fold
    // The gutter's section decisions by line; see LineGutter.
    required property var decisions
    // The unresolved conflicts by row line, for ConflictActionRows and the folded rows' labels.
    required property var conflicts
    // Whether ConflictActionRows and the resolved bands offer choices.
    required property bool offerChoices
    // The source names from the pane headers, for the conflict labels.
    required property string leftName
    required property string rightName
    // Whether the file takes choices now: it can be edited and no input is composing.
    required property bool choosing
    required property real tabStop
    required property bool wrapLines
    required property bool showWhitespace
    // The text never gets shorter than this; on a short window the page scrolls instead.
    required property real minimumTextHeight
    property alias editor: resultEditor
    property alias viewport: resultViewport
    property alias blocks: resultBlocks
    // byUser is set while the user scrolls the pane: dragging, flicking or the wheel, its
    // scroll bar, or keyboard focus in its text.
    signal lineHovered(int line)
    signal scrolled(bool byUser)
    // A conflict action for a scope; the owner previews it.
    signal choiceChosen(target: string, action: int)
    signal choiceFocused(target: string, active: bool)
    // Moves the cursor off a folded line to where the blocks say it goes.
    function settleCursor(): void {
        const position = resultEditor.cursorPosition
        const anchor = resultEditor.selectionStart === position ? resultEditor.selectionEnd
            : resultEditor.selectionStart
        const target = resultBlocks.settledPosition(position, anchor)
        if (target === position)
            return
        if (anchor !== position)
            resultEditor.moveCursorSelection(target, TextEdit.SelectCharacters)
        else
            resultEditor.cursorPosition = target
    }
    PaneHeader {
        pane: "result"
        Layout.fillWidth: true
        titleName: "resultLabel"
        title: qsTr("Result")
        identity: resultEditor.readOnly ? qsTr("Read-only") : qsTr("Editable")
        description: identity
    }
    ContextMenuHost {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: resultPane.minimumTextHeight
        Kirigami.Theme.colorSet: Kirigami.Theme.View
        Kirigami.Theme.inherit: false
        editor: resultEditor
        onPointerMenuRequested: position => resultMenu.popup(resultEditor, position.x, position.y)
        onKeyboardMenuRequested: {
            const rect = resultEditor.cursorRectangle
            resultMenu.popup(resultEditor, rect.x, rect.y + rect.height)
        }
        Rectangle {
            anchors.fill: parent
            color: Kirigami.Theme.backgroundColor
        }
        Flickable {
            id: resultViewport
            objectName: "resultViewport"
            // TextArea.flickable moves the text's background into this Flickable, out of the
            // TextArea's View colour set; give the Flickable the same set as the gutter.
            Kirigami.Theme.colorSet: Kirigami.Theme.View
            Kirigami.Theme.inherit: false
            anchors.fill: parent
            // Match source panes: fitting/wrapped text keeps the full height.
            anchors.bottomMargin: resultHorizontal.visible ? resultHorizontal.height : 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.horizontal: ScrollBar {
                id: resultHorizontal
                objectName: "resultHorizontalScrollBar"
                parent: resultViewport.parent
                anchors.left: resultViewport.left
                anchors.right: resultViewport.right
                anchors.bottom: parent.bottom
                height: implicitHeight
                policy: resultPane.wrapLines ? ScrollBar.AlwaysOff : ScrollBar.AsNeeded
                Accessible.name: qsTr("Result horizontal scroll")
            }
            ScrollBar.vertical: ScrollBar {
                id: resultBar
            }
            HoverHandler {
                id: textHover
                function updateLine(): void {
                    const y = point.position.y + resultViewport.contentY - resultEditor.y - resultEditor.topPadding
                    resultPane.lineHovered(hovered ? Math.floor(resultBlocks.lineAtY(y)) : -1)
                }
                onHoveredChanged: updateLine()
                onPointChanged: if (hovered) updateLine()
            }
            onContentYChanged: resultPane.scrolled(moving || !!resultBar && resultBar.pressed
                || resultEditor.activeFocus)
            TextArea.flickable: TextArea {
                id: resultEditor
                objectName: "resultText"
                // The adapter permits edits only after a lossless, durable load.
                readOnly: !resultPane.editorAdapter.editable
                selectByMouse: true
                persistentSelection: true
                textFormat: TextEdit.PlainText
                font: Kirigami.Theme.fixedWidthFont
                // Keep the style's own focus indication, but let the flat View
                // fill supply the idle background rather than an input frame.
                Binding {
                    target: resultEditor.background
                    property: "visible"
                    value: resultEditor.activeFocus
                }
                // Read by the C++ word-difference decoration: this pane, the line kinds its
                // backgrounds draw, and the text colours of those kinds' theme roles.
                readonly property var wordDifferenceStyle: ({
                    pane: "result",
                    lines: resultPane.marks.lines,
                    positive: Kirigami.Theme.positiveTextColor,
                    negative: Kirigami.Theme.negativeTextColor,
                    neutral: Kirigami.Theme.neutralTextColor,
                    disabled: Kirigami.Theme.disabledTextColor
                })
                tabStopDistance: resultPane.tabStop
                leftPadding: resultGutter.width + Kirigami.Units.largeSpacing
                rightPadding: Kirigami.Units.smallSpacing
                topPadding: Kirigami.Units.smallSpacing
                bottomPadding: Kirigami.Units.smallSpacing
                // Size to text rather than the native input background's minimum.
                // TextArea.flickable derives its content width from this too.
                implicitWidth: contentWidth + leftPadding + rightPadding
                width: resultPane.wrapLines ? resultViewport.width
                    : Math.max(resultViewport.width, implicitWidth)
                wrapMode: resultPane.wrapLines ? TextEdit.Wrap : TextEdit.NoWrap
                Accessible.name: qsTr("Editable result")
                Component.onCompleted: resultPane.editorAdapter.attach(resultEditor)
                // A document replacement must be spaced before the adapter restores
                // its cursor and viewport against the new layout.
                onTextChanged: resultBlocks.flushSpacing()
                onCursorPositionChanged: resultBlocks.queueCursorCheck()
                // Settle earlier cursor changes before recording this key's starting column.
                // The editor still handles the key; the blocks note where it takes the cursor.
                Keys.onPressed: (event) => {
                    resultPane.settleCursor()
                    resultBlocks.keyPressed(event.key)
                    event.accepted = false
                }
                ResultContextMenu {
                    id: resultMenu
                    editorAdapter: resultPane.editorAdapter
                    edits: resultPane.edits
                    editor: resultEditor
                }
            }
            FoldedRows {
                id: resultFolds
                objectName: "resultFoldedRows"
                width: Math.max(resultEditor.width, resultViewport.width)
                height: resultGutter.height
                gutter: resultGutter
                current: resultPane.current
                conflicts: resultPane.conflicts
                leftName: resultPane.leftName
                rightName: resultPane.rightName
                actionRows: resultActions
            }
            ResolvedBands {
                objectName: "resultResolvedBands"
                width: Math.max(resultEditor.width, resultViewport.width)
                height: resultGutter.height
                gutter: resultGutter
                decisions: resultPane.decisions
                leftName: resultPane.leftName
                rightName: resultPane.rightName
                offerActions: resultPane.offerChoices
                choosing: resultPane.choosing
                canUndo: resultPane.edits.undo.enabled
                trailingInset: resultBar.visible ? resultBar.width : 0
                actionRows: resultActions
                onChosen: (target, action) => resultPane.choiceChosen(target, action)
                onFocused: (target, active) => resultPane.choiceFocused(target, active)
                onUndoRequested: resultPane.edits.undo.trigger()
            }
            ConflictActionRows {
                id: resultActions
                objectName: "resultConflictActions"
                width: Math.max(resultEditor.width, resultViewport.width)
                height: resultGutter.height
                gutter: resultGutter
                leftName: resultPane.leftName
                rightName: resultPane.rightName
                actions: resultPane.offerChoices ? resultPane.conflicts : ({})
                choosing: resultPane.choosing
                trailingInset: resultBar.visible ? resultBar.width : 0
                labelWidth: resultFolds.labelMinimum
                onChosen: (target, action) => resultPane.choiceChosen(target, action)
                onFocused: (target, active) => resultPane.choiceFocused(target, active)
            }
            LineGutter {
                id: resultGutter
                objectName: "resultGutter"
                x: resultViewport.contentX
                width: implicitWidth
                height: Math.max(resultEditor.height, resultViewport.height)
                editor: resultEditor
                blocks: resultBlocks
                viewport: resultViewport
                marks: resultPane.marks
                currentConflictRanges: resultPane.currentConflictRanges
                folds: resultPane.fold.rows
                decisions: resultPane.decisions
            }
            LineBackgrounds {
                objectName: "resultBackgrounds"
                width: Math.max(resultEditor.width, resultViewport.width)
                height: resultGutter.height
                gutter: resultGutter
                current: resultPane.current
            }
        }
        WhitespaceMarkers {
            objectName: "resultWhitespace"
            anchors.fill: resultViewport
            anchors.leftMargin: resultGutter.width
            editor: resultEditor
            viewport: resultViewport
            blocks: resultBlocks
            active: resultPane.showWhitespace
        }
    }
    CodeRows {
        id: resultBlocks
        document: resultEditor.textDocument
        hidden: resultPane.fold.hidden
        // A fold can hide the line the cursor is on.
        onLayoutChanged: resultBlocks.queueCursorCheck()
        onCursorCheckDue: resultPane.settleCursor()
    }
}

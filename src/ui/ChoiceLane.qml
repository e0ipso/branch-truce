// The range context menus and conflict hover actions of one source pane. The lane covers the
// pane's text viewport and reserves none of its width. The source text's context-menu
// gestures open the menu of the range under the request. While the pointer is on the range of
// an unresolved conflict, that conflict's "Use this side" and "Both" show on the range's first
// row in view (SourceConflictActions). An empty range (a deletion) has no line of its own; its
// hit zone is the thin rule at its line boundary, where LineBackgrounds and the connector bands
// draw it: between the lines around the removed text, or after the last line at the end of the
// file. The next line does not reach it.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import org.kde.kirigami as Kirigami

Item {
    id: lane
    required property SourcePane pane
    required property ComparisonPresentation presentation
    // Joined section commands and their precise line scopes.
    required property list<comparisonRow> rows
    required property var rowModel
    required property real rowHeight
    // Whether the file takes choices now: it can be edited and no input is composing.
    required property bool choosing
    signal chosen(target: string, action: int)
    // The pointer is on a range's hover actions, for its highlight; an empty target when it leaves.
    signal hovered(target: string)
    signal focused(target: string, active: bool)
    // How far, in either direction, a pointer may be from a boundary rule and still reach it.
    readonly property real ruleTolerance: Kirigami.Units.smallSpacing
    // Whether a pointer at document y reaches the boundary rule at line.
    function onRule(line: int, y: real): bool {
        return Math.abs(y - pane.blocks.yAtLine(line)) <= ruleTolerance
    }
    // The index in rows of the empty range whose rule a pointer at document y reaches, or -1.
    // Hover resolves through this too, so it reaches the range that the menu opens.
    function ruleAt(y: real): int {
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].line === rows[i].end && onRule(rows[i].line, y))
                return i
        }
        return -1
    }
    // The index in rows of the range a menu request reaches, or -1. A pointer request
    // gives {y}, its document y in the source text; a keyboard request gives {position},
    // the cursor's character position. A pointer within ruleTolerance of an empty range's
    // rule reaches that range first. The keyboard reaches an empty range with the cursor
    // at its boundary, where no other range holds the cursor's line.
    function rangeAt(request: var): int {
        const blocks = pane.blocks
        const pointer = request.y !== undefined
        const line = pointer ? Math.floor(blocks.lineAtY(request.y)) : blocks.lineAt(request.position)
        const rule = pointer ? ruleAt(request.y) : -1
        if (rule >= 0)
            return rule
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].line < rows[i].end && line >= rows[i].line && line < rows[i].end)
                return i
        }
        if (!pointer) {
            for (let i = 0; i < rows.length; ++i) {
                if (rows[i].line === rows[i].end && rows[i].choice.sourceUtf16Begin === request.position)
                    return i
            }
        }
        return -1
    }
    // Context inspection uses the source editor, including decided ranges and
    // precise lines after a range's first row. The popup never anchors to chrome
    // that disappears when a choice completes.
    function openMenuAt(request: var, x: real, y: real): bool {
        if (!visible)
            return false
        const index = rangeAt(request)
        const row = index < 0 ? null : menus.itemAt(index) as ChoiceMenu
        return !!row && row.openMenuAt(pane.editor, x, y)
    }
    // Counts relayouts of the pane's text, so the hover actions follow them.
    property int layoutRevision: 0
    Connections {
        target: lane.pane.blocks
        function onLayoutChanged(): void { ++lane.layoutRevision }
    }
    // The index in rows of the range under the pointer, found as the range menu finds it, or
    // -1. It follows relayouts through layoutRevision. It reads the source text's own hover
    // observer. A hover handler on this lane, which covers the whole viewport, would stop Qt's
    // hover traversal before it reached the text.
    readonly property int hoveredRow: pane.hoveredLine > 0 && layoutRevision >= 0
        ? rangeAt({y: pane.hoveredY}) : -1
    // Explicit geometry arguments keep the mapped viewport current across split and header changes.
    function viewportIn(paneX: real, paneY: real, paneWidth: real, paneHeight: real,
                        viewportX: real, viewportY: real, viewportWidth: real, viewportHeight: real,
                        surfaceY: real): rect {
        const origin = pane.viewport.mapToItem(lane.parent, 0, 0)
        return Qt.rect(origin.x, origin.y, viewportWidth, viewportHeight)
    }
    readonly property rect viewportRect: viewportIn(pane.x, pane.y, pane.width, pane.height,
        pane.viewport.x, pane.viewport.y, pane.viewport.width, pane.viewport.height, pane.viewport.parent.y)
    x: viewportRect.x
    y: viewportRect.y
    width: viewportRect.width
    height: viewportRect.height
    visible: width > 0
    clip: true
    // The edge that faces the result is the right edge when the pane is in the left half of
    // the comparison, which a mirrored layout changes.
    readonly property bool facesRight: !!parent && x + width / 2 < parent.width / 2
    // The space between the hover actions and the edge that faces the result. The native
    // scroll bar keeps its whole hit area; only the actions move inward.
    readonly property real actionInset: Kirigami.Units.smallSpacing + (facesRight ? pane.verticalScrollBarWidth : 0)
    // The y in the lane of a 1-based line's top. revision is layoutRevision, so a binding
    // follows relayouts.
    function lineTop(line: int, revision: int, contentY: real): real {
        return pane.editor.y + pane.editor.topPadding + pane.blocks.yAtLine(line) - contentY
    }
    // The y in the lane of the first visual row of lines [line, end) that is wholly in view,
    // or -1 when none is. It is the range's first row unless the pane has scrolled that row
    // out of view; then it is the row nearest the top of the view. Wrapped lines have several
    // rows. revision is layoutRevision, so a binding follows relayouts.
    function firstRowInView(line: int, end: int, revision: int, contentY: real, height: real): real {
        const first = lineTop(line, revision, contentY)
        if (first >= 0 && first + rowHeight <= height)
            return first
        if (first >= height || lineTop(end, revision, contentY) <= 0)
            return -1
        // A document y plus offset is a y in the lane.
        const offset = first - pane.blocks.yAtLine(line)
        const shown = pane.blocks.between(-offset, height - offset)
        for (let i = 0; i < shown.length; ++i) {
            const block = shown[i]
            if (block.number < line || block.number >= end || block.rowHeight <= 0)
                continue
            // The block's first row whose top is in view. The small allowance keeps a row
            // whose top is exactly at the top of the view.
            const above = Math.max(0, Math.ceil((-offset - block.top) / block.rowHeight - 0.001))
            const top = offset + block.top + above * block.rowHeight
            if (above * block.rowHeight < block.height && top + rowHeight <= height)
                return top
        }
        return -1
    }
    Repeater {
        id: menus
        model: lane.rowModel
        delegate: ChoiceMenu {
            presentation: lane.presentation
            choosing: lane.choosing
            contextEditor: lane.pane.editor
            edits: lane.pane.edits
            onFocused: (target, active) => lane.focused(target, active)
            onChosen: (target, action) => lane.chosen(target, action)
        }
    }
    Repeater {
        id: conflictActions
        model: lane.rowModel
        delegate: SourceConflictActions {
            id: actions
            required property int index
            readonly property bool emptyRange: actions.modelData.line === actions.modelData.end
            // The top in the lane of the range's first row in view, or -1. An empty range has
            // no row; its actions sit centred on its boundary rule.
            readonly property real rowTop: emptyRange
                ? lane.lineTop(actions.modelData.line, lane.layoutRevision, lane.pane.viewport.contentY)
                    - lane.rowHeight / 2
                : lane.firstRowInView(actions.modelData.line, actions.modelData.end, lane.layoutRevision,
                    lane.pane.viewport.contentY, lane.height)
            presentation: lane.presentation
            rowHeight: lane.rowHeight
            choosing: lane.choosing
            facesRight: lane.facesRight
            // The actions stay in the half of the row that faces the result, so they hide at
            // most half of its text. When their text does not fit there, they show icons only.
            compact: lane.actionInset + actions.wideWidth >= lane.width / 2
            rangeHovered: lane.hoveredRow === actions.index
            contextEditor: lane.pane.editor
            x: facesRight ? lane.width - lane.actionInset - width : lane.actionInset
            y: rowTop
            visible: actions.open && rowTop >= 0 && rowTop + lane.rowHeight <= lane.height
            onHovered: target => lane.hovered(target)
            onFocused: (target, active) => lane.focused(target, active)
            onChosen: (target, action) => lane.chosen(target, action)
        }
    }
}

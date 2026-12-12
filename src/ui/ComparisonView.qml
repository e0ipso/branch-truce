// The comparison of one file: the reading controls, the source and result panes with the
// connector bands between them, each conflict's actions on the result, the source range
// menus and hover actions, and the earlier version below.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: comparison
    objectName: "comparisonView"
    spacing: Kirigami.Units.smallSpacing
    required property ResultEditorAdapter editorAdapter
    required property FileNavigator navigator
    required property SessionLoader loader
    required property SelectedFile file
    required property EditActions edits
    readonly property bool inputMethodComposing: resultPane.editor.inputMethodComposing
    property bool wrapLines: false
    property bool showWhitespace: false
    property bool showEarlier: false
    // Text panes never get shorter than this many lines; on a short window the page scrolls instead.
    property int minimumPaneLines: 8
    // Shows the raw lines of every conflict-marker block instead of folding them.
    property bool showMarkers: false
    // Asks for showMarkers, because something the user asked for is on a folded line.
    signal markersRevealed()
    // Enables the conflicts' Result actions, the source range menus and the source hover actions.
    property bool showChoices: true
    // A choice of action for a scope; the owner previews it when it needs confirming.
    signal choiceChosen(target: string, action: int)
    readonly property bool choosing: !!file.canEdit && !inputMethodComposing
    readonly property ComparisonPresentation presentation: file.comparison
    readonly property var markerFold: paneMarks.fold
    // The editor adapter picks Breeze Light or Breeze Dark syntax colours from its lightness.
    readonly property color schemeBackground: Kirigami.Theme.backgroundColor

    // Pointer and focus are temporary decoration; navigation remains untouched.
    property string hoverOwner: ""
    property var hoverTarget: null
    property var focusTarget: null
    property string focusOwner: ""
    onFileChanged: {
        hoverOwner = ""
        hoverTarget = null
        focusOwner = ""
        focusTarget = null
    }
    function setFocus(id: string, active: bool): void {
        if (active) {
            focusOwner = id
            focusTarget = presentation.choiceTarget(id)
        } else if (focusOwner === id) {
            focusOwner = ""
            focusTarget = null
        }
    }
    readonly property var decorationTarget: {
        const generation = presentation.generation
        if (hoverTarget && hoverTarget.generation === generation) return hoverTarget
        if (focusTarget && focusTarget.generation === generation) return focusTarget
        return navigator.target
    }
    function setHover(owner: string, target: var): void {
        if (target) {
            hoverOwner = owner
            hoverTarget = target
        } else if (hoverOwner === owner) {
            hoverOwner = ""
            hoverTarget = null
        }
    }
    function bandTarget(side: string, band: var): var {
        return {scope: "decoration", fileId: presentation.fileId, revision: presentation.revision,
            correspondence: presentation.correspondence, generation: presentation.generation,
            side: side, sourceBegin: band.sourceBegin,
            sourceEnd: band.sourceEnd, resultBegin: band.resultBegin, resultEnd: band.resultEnd}
    }
    function resultTargetAt(line: int): var {
        const target = presentation.targetAt("result", line)
        if (target.scope) return target
        for (const projection of [leftBands, rightBands]) {
            const band = projection.bandForLine(line, true)
            if (band.kind)
                return bandTarget(projection.side, band)
        }
        return null
    }
    // The hover target of a source pane's pointer at line and document y. It reaches an
    // empty range (a deletion) from its rule, through the hit zone the range menu uses,
    // and a line reaches only a range that holds it, never the deletion before it.
    function sourceTargetAt(lane: ChoiceLane, projection: ConnectorBands, line: int, y: real): var {
        const side = lane.pane.paneName
        const rule = lane.ruleAt(y)
        if (rule >= 0)
            return presentation.choiceTarget(lane.rows[rule].choice.id)
        const bands = projection.bands
        for (let i = 0; i < bands.length; ++i) {
            const band = bands[i]
            if (band.sourceBegin === band.sourceEnd && lane.onRule(band.sourceBegin, y))
                return bandTarget(side, band)
        }
        const target = presentation.targetHolding(side, line)
        if (target.scope)
            return target
        const held = projection.bandHolding(line, false)
        return held.kind ? bandTarget(side, held) : null
    }
    function editorNamed(name: string): TextArea {
        return panesByRole.editor(name) as TextArea
    }
    function openSearch(): void { readingBar.open() }
    function updateSearch(): void {
        passageSearch.update(readingBar.query, readingBar.caseSensitive, readingBar.visible)
    }
    function findPassage(forward: bool): void {
        const name = passageSearch.scope
        const match = passageSearch.find(name, readingBar.query, forward)
        if (match.begin < 0)
            return
        if (name === "result" && resultPane.blocks.hiddenWithin(match.begin, match.end))
            markersRevealed()
        editorNamed(name).select(match.begin, match.end)
        updateSearch()
        panesByRole.follow(name)
    }
    PaneMarks { id: paneMarks; presentation: comparison.presentation; markersShown: comparison.showMarkers }
    function navigationRanges(pane: string, target: var): var {
        return paneMarks.current(pane, target, file.fileId, presentation.passages, presentation.contributions, resultPane.blocks)
    }
    // Each projection follows the two text layouts and their scrolling positions.
    component BandProjection: ConnectorBands {
        required property SourcePane pane
        side: pane.paneName
        passages: comparison.presentation.passages
        contributions: comparison.presentation.contributions
        markerBlocks: comparison.presentation.markerBlocks
        fold: comparison.markerFold
        current: comparison.navigationRanges(pane.paneName, comparison.decorationTarget)
        sourceBlocks: pane.blocks
        resultBlocks: resultPane.blocks
        sourceParentY: pane.viewport.parent.y
        resultParentY: resultPane.viewport.parent.y
        sourceEditorY: pane.editor.y
        resultEditorY: resultPane.editor.y
        sourcePadding: pane.editor.topPadding
        resultPadding: resultPane.editor.topPadding
        sourceScroll: pane.viewport.contentY
        resultScroll: resultPane.viewport.contentY
        viewportHeight: pane.viewport.height
        rule: Kirigami.Units.smallSpacing / 2
    }
    BandProjection { id: leftBands; pane: leftPane }
    BandProjection { id: rightBands; pane: rightPane }
    readonly property var resultSections: paneMarks.sections
    readonly property var activeConflict: {
        const editor = resultPane.editor
        const step = navigator.target
        // A conflict step selects through the final newline, so its caret can sit on the following line.
        const stepped = step.mode === "conflict" && step.scope === "result" && presentation.accepts(step)
            && editor.selectionStart === step.utf16Begin && editor.selectionEnd === step.utf16End
            && editor.cursorPosition === step.utf16End
        const position = stepped ? step.utf16Begin : editor.cursorPosition
        return presentation.activeConflict(resultPane.blocks.lineAt(position), presentation.generation, showMarkers)
    }
    function currentConflictRanges(pane: string): var {
        return activeConflict.ranges ? (activeConflict.ranges[pane] || []) : []
    }
    function followEarlier(): void {
        panesByRole.paneShown(earlierPane.paneName)
    }
    // A newly selected file opens with the region the editor put its cursor on
    // at the reference row of every pane, or at the top without one. A
    // navigation in the file since then keeps its own position.
    function placePanes(): void {
        const target = editorAdapter.placement
        if (!target || !presentation.accepts(target))
            return
        const navigation = navigator.target
        if (presentation.accepts(navigation) && navigation.fileId === target.fileId
                && (navigation.scope === "result" || navigation.scope === "unmapped-source"))
            return
        // The result first, then a source for a region the result does not map.
        const leads = ["result", leftPane.paneName, rightPane.paneName]
        for (let i = 0; i < leads.length; ++i) {
            const ranges = navigationRanges(leads[i], target)
            if (ranges.length > 0) {
                panesByRole.place(leads[i], ranges[0][0])
                return
            }
        }
        panesByRole.place("result", 1)
    }
    // Edit's preview resolved to this UTF-16 offset of the result: put the cursor
    // there for manual editing, showing the markers when it lies in a folded block.
    function editConflictAt(position: int): void {
        if (position < 0)
            return
        if (resultPane.blocks.hiddenAt(position)) {
            markersRevealed()
            Qt.callLater(placeEditCursor, position)
        } else {
            placeEditCursor(position)
        }
    }
    function placeEditCursor(position: int): void {
        const editor = resultPane.editor
        editor.forceActiveFocus(Qt.OtherFocusReason)
        editor.cursorPosition = Math.min(position, editor.length)
        panesByRole.follow("result")
    }
    function followNavigation(): void {
        const target = navigator.target
        if (presentation.accepts(target) && target.scope === "result") {
            resultPane.editor.forceActiveFocus(Qt.ShortcutFocusReason)
            panesByRole.follow("result")
        }
    }
    Connections {
        target: comparison.editorAdapter
        function onPlaced(): void { Qt.callLater(comparison.placePanes) }
    }
    Connections {
        target: comparison.navigator
        function onChanged(): void { Qt.callLater(comparison.followNavigation) }
    }
    // Shows the markers when the cursor is on a folded line, as after going to a marker.
    function revealCursorLine(): void {
        if (resultPane.blocks.hiddenAt(resultPane.editor.cursorPosition))
            markersRevealed()
    }
    Component.onCompleted: {
        editorAdapter.setSyntaxBackground(schemeBackground)
        Qt.callLater(placePanes)
    }
    onSchemeBackgroundChanged: editorAdapter.setSyntaxBackground(schemeBackground)

    function paneMinimumHeight(lines: int): real {
        return Math.ceil(lines * rowHeight + resultPane.editor.topPadding
            + resultPane.editor.bottomPadding)
    }
    TextMetrics {
        id: tabMetrics
        font: resultPane.editor.font
        text: "    "
    }
    // Measure actual spaces and update when the desktop's fixed-width font changes.
    // Some font files report a different average width from their glyph advances.
    readonly property real tabStop: tabMetrics.advanceWidth
    // The same laid-out advance used by gutters, bands and scroll mapping.
    // CodeRows owns the line distance; no consumer adds a second gap.
    readonly property real rowHeight: Math.ceil(resultPane.blocks.rowHeight)
    // The panes by role, scrolled together through the file's passages.
    ComparisonPanes {
        id: panesByRole
        left: leftPane
        result: resultPane
        right: rightPane
        earlier: earlierPane
        passages: comparison.presentation.passages
        lineSpacing: comparison.rowHeight
    }
    PassageSearch {
        id: passageSearch
        panes: panesByRole
        earlierShown: comparison.showEarlier && !!comparison.file.earlier && !!comparison.file.earlier.available
        matchColor: Qt.alpha(Kirigami.Theme.neutralBackgroundColor, 0.75)
        onScopeIndexChanged: comparison.updateSearch()
    }

    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: comparison.openSearch()
    }
    Shortcut {
        sequence: "Esc"
        enabled: readingBar.visible
        onActivated: readingBar.visible = false
    }
    Connections {
        target: comparison.editorNamed(passageSearch.scope) as TextEdit
        function onTextChanged(): void { comparison.updateSearch() }
        function onSelectionStartChanged(): void { comparison.updateSearch() }
        function onSelectionEndChanged(): void { comparison.updateSearch() }
    }
    ReadingBar {
        id: readingBar
        Layout.fillWidth: true
        search: passageSearch
        visible: false
        onChanged: comparison.updateSearch()
        onFindRequested: forward => comparison.findPassage(forward)
    }
    // Both captured sources share layout, reading controls and scope routing.
    component ComparedSource: SourcePane {
        id: sourcePane
        required property ChoiceLane choices
        readonly property bool leftSide: paneName === "stage2"
        edits: comparison.edits
        function openChoicesAt(request: var, x: real, y: real): bool {
            return choices.openMenuAt(request, x, y)
        }
        SplitView.minimumWidth: Kirigami.Units.gridUnit * 8
        SplitView.preferredWidth: panes.defaultPaneWidth
        source: leftSide ? comparison.file.stage2 : comparison.file.stage3
        versionName: source.commitId === (leftSide ? comparison.loader.stage2CommitId : comparison.loader.stage3CommitId)
            ? (leftSide ? comparison.loader.stage2Name : comparison.loader.stage3Name) : ""
        marks: paneMarks.lineMarks[paneName]
        current: comparison.navigationRanges(paneName, comparison.decorationTarget)
        currentConflictRanges: comparison.currentConflictRanges(paneName)
        tabStop: comparison.tabStop
        wrapLines: comparison.wrapLines
        showWhitespace: comparison.showWhitespace
        minimumTextHeight: comparison.paneMinimumHeight(comparison.minimumPaneLines)
        onLineHovered: (line, y) => comparison.setHover(paneName,
            line > 0 ? comparison.sourceTargetAt(choices, leftSide ? leftBands : rightBands, line, y) : null)
        onScrolled: byUser => panesByRole.paneScrolled(paneName, byUser)
        onEditorCompleted: comparison.editorAdapter.attachSource(sourcePane.editor)
    }
    // The source range menus and hover actions reserve no pane space.
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        // A SplitView does not pass its panes' minimum height on to the layout.
        Layout.minimumHeight: Math.max(leftPane.Layout.minimumHeight, resultPane.Layout.minimumHeight,
            rightPane.Layout.minimumHeight)
        SplitView {
            id: panes
            objectName: "comparisonPanes"
            anchors.fill: parent
            orientation: Qt.Horizontal
            // Each handle includes its two overlaid hairlines. Reserve both
            // handles once before sharing the usable width among the panes.
            readonly property real connectorWidth: Kirigami.Units.gridUnit
            readonly property real defaultPaneWidth: Math.max(0, width - 2 * connectorWidth) / 3
            handle: ConnectorHandle {
                id: connectorHandle
                implicitWidth: panes.connectorWidth
                result: resultPane
                source: connectorHandle.leftSide ? leftPane : rightPane
                projection: connectorHandle.leftSide ? leftBands : rightBands
                onBandHovered: band => comparison.setHover(connectorHandle.source.paneName + "Band",
                    band ? comparison.bandTarget(connectorHandle.source.paneName, band) : null)
            }
            ComparedSource { id: leftPane; paneName: "stage2"; paneRole: qsTr("Left source"); choices: leftChoices }
            ResultPane {
                id: resultPane
                edits: comparison.edits
                SplitView.minimumWidth: Kirigami.Units.gridUnit * 10
                SplitView.preferredWidth: panes.defaultPaneWidth
                editorAdapter: comparison.editorAdapter
                marks: paneMarks.lineMarks.result
                current: comparison.navigationRanges("result", comparison.decorationTarget)
                currentConflictRanges: comparison.currentConflictRanges("result")
                fold: comparison.markerFold
                decisions: comparison.resultSections.decisions
                conflicts: comparison.resultSections.actions || ({})
                offerChoices: comparison.showChoices
                leftName: leftPane.title
                rightName: rightPane.title
                choosing: comparison.choosing
                onChoiceChosen: (target, action) => comparison.choiceChosen(target, action)
                onChoiceFocused: (target, active) => comparison.setFocus(target, active)
                tabStop: comparison.tabStop
                wrapLines: comparison.wrapLines
                showWhitespace: comparison.showWhitespace
                minimumTextHeight: comparison.paneMinimumHeight(comparison.minimumPaneLines)
                onLineHovered: line => comparison.setHover("result", line > 0 ? comparison.resultTargetAt(line) : null)
                onScrolled: byUser => panesByRole.paneScrolled("result", byUser)
            }
            ComparedSource { id: rightPane; paneName: "stage3"; paneRole: qsTr("Right source"); choices: rightChoices }
        }
        Item {
            id: scopedChoices
            objectName: "scopedChoices"
            anchors.fill: parent
            visible: comparison.showChoices
            ChoiceLane {
                id: leftChoices
                pane: leftPane
                presentation: comparison.presentation
                rows: comparison.presentation.leftRows
                rowModel: comparison.presentation.leftRowModel
                rowHeight: comparison.rowHeight
                choosing: comparison.choosing
                onHovered: target => comparison.setHover(leftPane.paneName + "Choice",
                    target ? comparison.presentation.choiceTarget(target) : null)
                onFocused: (target, active) => comparison.setFocus(target, active)
                onChosen: (target, action) => comparison.choiceChosen(target, action)
            }
            ChoiceLane {
                id: rightChoices
                pane: rightPane
                presentation: comparison.presentation
                rows: comparison.presentation.rightRows
                rowModel: comparison.presentation.rightRowModel
                rowHeight: comparison.rowHeight
                choosing: comparison.choosing
                onHovered: target => comparison.setHover(rightPane.paneName + "Choice",
                    target ? comparison.presentation.choiceTarget(target) : null)
                onFocused: (target, active) => comparison.setFocus(target, active)
                onChosen: (target, action) => comparison.choiceChosen(target, action)
            }
        }
    }
    SourcePane {
        id: earlierPane
        edits: comparison.edits
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(comparison.height / 3, Kirigami.Units.gridUnit * 10)
        visible: comparison.showEarlier && !!comparison.file.earlier && !!comparison.file.earlier.available
        paneName: "earlier"
        paneRole: qsTr("Earlier-version context · read-only")
        source: comparison.file.earlier || ({})
        marks: paneMarks.lineMarks.earlier
        current: comparison.navigationRanges(earlierPane.paneName, comparison.decorationTarget)
        tabStop: comparison.tabStop
        wrapLines: comparison.wrapLines
        showWhitespace: comparison.showWhitespace
        minimumTextHeight: comparison.paneMinimumHeight(3)
        onScrolled: byUser => panesByRole.paneScrolled(earlierPane.paneName, byUser)
        onEditorCompleted: comparison.editorAdapter.attachSource(earlierPane.editor)
        onVisibleChanged: if (visible)
            Qt.callLater(comparison.followEarlier)
    }
}

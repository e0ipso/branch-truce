// The main window brings the session sidebar, comparison workspace and completion dialogs together.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: window
    required property SessionModel files
    required property SessionLoader loader
    required property Selection selection
    required property SelectedFile selectedFile
    required property CommandFeedback feedback
    required property FileCommands commands
    required property ChoicePreviewFlow choices
    required property FileNavigator navigator
    required property ResultEditorAdapter editor
    required property SessionCompletion completion
    required property MergetoolStatus mergetool
    // Hiding the file list keeps the selected file, the editor location and the unsaved result.
    property bool fileListVisible: true
    property bool previewRequested: false
    // Where an applied Edit puts the result cursor, as a UTF-16 offset, or -1.
    property int editRequested: -1
    readonly property bool supportedSelection: selectedFile.supported
    readonly property bool binarySelection: selectedFile.binaryExcluded
    readonly property string selectedAddCommand: OutsideAppText.gitAddCommand(selectedFile.pathBytes)
    // The last part of the repository path, or empty when no repository is open.
    readonly property string repositoryName: loader.repositoryRoot.replace(/\/$/, "").split("/").pop()
    // Fills %1, %2 and so on in one pass, so repository text in a value is never
    // read as another placeholder.
    function fill(template: string, values: list<string>): string {
        return template.replace(/%(\d)/g, (match, index) => index > 0 && index <= values.length ? values[index - 1] : match);
    }
    function selectedProblemExplanation(): string {
        const path = selectedFile.path;
        const name = path.slice(path.lastIndexOf("/") + 1);
        const identity = name === path ? name : fill(qsTr("%1 (%2)"), [name, path]);
        if (selectedFile.support === FileStates.SupportKind.LargeFile)
            return qsTr("Are you sure you want to load it?");
        if (selectedFile.support === FileStates.SupportKind.Unreadable)
            return qsTr("Branch Truce could not read %1. Check that the file is available and readable before resolving it outside Branch Truce. It remains outstanding until Git reports it resolved.").arg(identity);
        const guidance = binarySelection
            ? qsTr("Resolve %1 with another tool.").arg(identity)
            : qsTr("Branch Truce cannot edit %1. Inspect the file and resolve it with another tool.").arg(identity);
        if (selectedAddCommand.length === 0)
            return qsTr("%1\n\nThis path cannot be represented safely in a copyable shell command. Stage the exact path with another tool after resolving it. It stays in this list and remains outstanding until Git reports it resolved.").arg(guidance);
        return fill(qsTr("%1 Then run this command from the repository root:\n%2\n\nIt stays in this list and remains outstanding until Git reports it resolved."),
            [guidance, selectedAddCommand]);
    }
    // Every conflict action and line choice previews here and applies through the same flow.
    function choose(target: string, action: int): void {
        window.choices.cancel();
        window.editRequested = -1;
        window.previewRequested = true;
        const accepted = window.choices.previewChoice(selectedFile.fileId, selectedFile.currentRevision, target, action);
        window.previewRequested = accepted && window.choices.previewPending;
    }
    function chooseNonConflicting(scope: int): void {
        window.choices.cancel();
        window.previewRequested = true;
        const accepted = window.choices.previewNonConflicting(selectedFile.fileId, selectedFile.currentRevision, scope);
        window.previewRequested = accepted && window.choices.previewPending;
    }
    function chooseWholeFile(side: int): void {
        window.choices.cancel();
        window.previewRequested = true;
        const accepted = window.choices.previewWholeFile(selectedFile.fileId, selectedFile.currentRevision, side);
        window.previewRequested = accepted && window.choices.previewPending;
    }
    Connections {
        target: window.choices
        function onPreviewPendingChanged(): void {
            if (!window.choices.previewPending)
                window.previewRequested = false;
        }
        // Edit changes no text; once applied, its cursor goes into the conflict.
        function onApplyFinished(scope: int, request: string, succeeded: bool): void {
            const position = window.editRequested;
            window.editRequested = -1;
            if (scope === ChoicePreviewFlow.Scope.Choice && succeeded && position >= 0)
                comparison.editConflictAt(position);
        }
        function onReady(scope: int): void {
            if (!window.previewRequested || !window.choices.previewReady)
                return;
            window.previewRequested = false;
            if (scope === ChoicePreviewFlow.Scope.Choice) {
                const preview = window.choices.choicePreview;
                if (preview.confirmationRequired) {
                    replacementDialog.open();
                } else {
                    window.editRequested = preview.edit ? preview.editAt : -1;
                    window.choices.applyChoice(false);
                }
            } else if (scope === ChoicePreviewFlow.Scope.NonConflicting) {
                nonConflictingDialog.open();
            } else {
                wholeFileDialog.open();
            }
        }
    }
    // Refused while an input method composes, so the composition keeps its place.
    function toggleFileList(): bool {
        if (comparison.inputMethodComposing)
            return false;
        editor.holdLocation();
        fileListVisible = !fileListVisible;
        editor.restoreLocation();
        return true;
    }
    // The placeholder for a session with nothing to list: an empty session, an unsupported
    // operation and a failed open are three different messages.
    function sessionPlaceholderIcon(state: int): string {
        switch (state) {
        case SessionLoader.StartupState.Error: return "dialog-error"
        case SessionLoader.StartupState.Unsupported: return "unknown"
        default: return "checkmark"
        }
    }
    function sessionPlaceholderText(state: int): string {
        switch (state) {
        case SessionLoader.StartupState.Error: return qsTr("Could not open the conflicts")
        case SessionLoader.StartupState.Unsupported: return qsTr("This operation is outside Branch Truce")
        default: return qsTr("No conflicted files")
        }
    }
    // Kirigami notices and the shared tooltip detect rich text, and their text can carry a path,
    // a label or Git output from the repository. They offer no text format, so set plain text on
    // the item and every label inside it: markup then shows as typed and loads nothing.
    function showPlainText(item: Item): void {
        const pending = [item];
        while (pending.length > 0) {
            const next = pending.pop();
            if (next["textFormat"] !== undefined)
                next["textFormat"] = Text.PlainText;
            pending.push(...next.children);
        }
    }
    function retryPendingRecoveryAndClose(): void {
        if (completion.retryPendingRecovery())
            window.close();
    }
    Connections {
        target: window.completion
        function onRecoveryRetried(succeeded: bool): void {
            if (succeeded)
                window.close();
            else
                recoveryCloseDialog.open();
        }
    }
    // Closing the window is an ordinary finish action: with work outstanding it
    // opens the handoff instead, where leaving is a deliberate choice. Input that
    // recovery could not keep blocks the close until it is kept or the user cancels.
    onClosing: close => {
        // Queue typing first. The handoff waits for durability; a failure offers retry.
        window.commands.recordTyping();
        if (window.files.hasPendingRecovery) {
            close.accepted = false;
            recoveryCloseDialog.open();
            return;
        }
        if (window.completion.outcome.length > 0 || window.files.totalFiles === 0
                || window.completion.handoff.clean)
            return;
        close.accepted = false;
        handoffDialog.open();
    }
    Kirigami.PromptDialog {
        id: recoveryCloseDialog
        objectName: "recoveryCloseDialog"
        title: qsTr("Pending input needs recovery")
        subtitle: qsTr("Recovery could not keep the pending input. Retry before closing, or cancel to keep this window open.")
        dialogType: Kirigami.PromptDialog.Warning
        standardButtons: Kirigami.Dialog.Retry | Kirigami.Dialog.Cancel
        onAccepted: window.retryPendingRecoveryAndClose()
    }
    HandoffDialog {
        id: handoffDialog
        completion: window.completion
        onPlainTextRequested: item => window.showPlainText(item)
        rowDelegate: HandoffRow {
            selection: window.selection
            onRouted: handoffDialog.close()
            onDiscardStagedRequested: {
                handoffDialog.close();
                discardStagedDialog.ask(window.selectedFile.fileId, window.selectedFile.currentRevision);
            }
        }
    }
    DiscardStagedDialog {
        id: discardStagedDialog
        commands: window.commands
        feedback: window.feedback
        selectedFile: window.selectedFile
        onPlainTextRequested: item => window.showPlainText(item)
    }
    WholeFileDialog {
        id: wholeFileDialog
        choices: window.choices
        feedback: window.feedback
        composing: comparison.inputMethodComposing
    }
    NonConflictingDialog {
        id: nonConflictingDialog
        choices: window.choices
        feedback: window.feedback
        composing: comparison.inputMethodComposing
    }
    EditActions {
        id: resultEdits
        editor: window.editor
        commands: window.commands
        file: window.selectedFile
        composing: comparison.inputMethodComposing
    }
    ReplacementDialog {
        id: replacementDialog
        choices: window.choices
        feedback: window.feedback
        selectedFile: window.selectedFile
        composing: comparison.inputMethodComposing
    }
    // The header button and the session placeholder share this action. It is disabled while
    // the loader refuses a switch; the header tooltip then gives the reason.
    Kirigami.Action {
        id: openRepositoryAction
        objectName: "openRepositoryAction"
        text: qsTr("Open repository…")
        icon.name: "document-open-folder"
        enabled: window.loader.canOpenAnother
        onTriggered: {
            // Queue typing first, as a close does, so the session store has it before the switch.
            window.commands.recordTyping();
            if (window.loader.holdsUserWork())
                openRepositoryDialog.open();
            else
                window.loader.chooseAnotherRepository();
        }
    }
    // The drafts and decisions stay in this repository's recovery store, so the switch
    // loses nothing. The dialog says so before the folder picker opens.
    Kirigami.PromptDialog {
        id: openRepositoryDialog
        objectName: "openRepositoryDialog"
        title: qsTr("Open another repository?")
        subtitle: window.fill(qsTr("The drafts and decisions for %1 stay saved. They come back when you open %1 again."),
            [window.repositoryName])
        dialogType: Kirigami.PromptDialog.Information
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        // The subtitle names the repository.
        onAboutToShow: window.showPlainText(contentItem)
        onAccepted: {
            close();
            window.loader.chooseAnotherRepository();
        }
        Component.onCompleted: {
            const confirm = standardButton(Kirigami.Dialog.Ok);
            confirm.objectName = "confirmOpenRepository";
            confirm.text = qsTr("Open Another Repository…");
            confirm.icon.name = "document-open-folder";
            const keep = standardButton(Kirigami.Dialog.Cancel);
            keep.objectName = "keepSession";
            keep.text = qsTr("Keep This Session");
        }
    }
    Kirigami.Action {
        id: selectedDetailsAction
        objectName: "selectedProblemDetailsAction"
        text: qsTr("Technical details")
        icon.name: "documentinfo"
        enabled: window.selectedFile.supportDetail.length > 0
        onTriggered: selectedDetailsDialog.open()
    }
    // Loading may be slow, so a file over the line threshold waits for this.
    Kirigami.Action {
        id: loadLargeFileAction
        objectName: "loadLargeFileAction"
        text: qsTr("Load")
        icon.name: "document-open"
        onTriggered: window.commands.loadLargeFile(window.selectedFile.fileId)
    }
    Kirigami.Dialog {
        id: selectedDetailsDialog
        objectName: "selectedProblemDetails"
        title: qsTr("File diagnostics")
        standardButtons: Kirigami.Dialog.Close
        preferredWidth: Kirigami.Units.gridUnit * 30
        DialogBody {
            PlainLabel {
                objectName: "selectedProblemDiagnosticPath"
                Layout.fillWidth: true
                text: window.selectedFile.path
                font.bold: true
                wrapMode: Text.WrapAnywhere
            }
            TextArea {
                objectName: "selectedProblemDiagnostic"
                Layout.fillWidth: true
                text: window.selectedFile.supportDetail
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                Accessible.name: qsTr("Captured file diagnostic")
            }
        }
    }
    width: Kirigami.Units.gridUnit * 70
    height: Kirigami.Units.gridUnit * 40
    // Native grid units let the minimum follow the desktop font size.
    minimumWidth: Kirigami.Units.gridUnit * 48
    minimumHeight: Kirigami.Units.gridUnit * 28
    visible: true
    title: qsTr("Branch Truce")
    pageStack.initialPage: Kirigami.Page {
        id: sessionPage
        padding: 0
        title: window.loader.operation || qsTr("Open conflict session")
        // Every attached tooltip uses one shared popup, and some name a path or a branch.
        Component.onCompleted: window.showPlainText(ToolTip.toolTip.contentItem)
        // The header names the repository and operation; progress stays in the footer.
        titleDelegate: RowLayout {
            id: headerRow
            // The row takes only the width its items ask for, so the room comes from the page.
            // The page header keeps a medium spacing at each side.
            readonly property real available: sessionPage.width - 2 * Kirigami.Units.mediumSpacing
            // What the toggle, the separator, the heading, the session toolbar and the spaces
            // between all items take. The open button and the operation text share the rest.
            readonly property real fixedWidth: fileListToggle.implicitWidth + openRepositorySeparator.implicitWidth
                + Math.max(repositoryHeading.Layout.minimumWidth,
                    Math.min(repositoryHeading.implicitWidth, repositoryHeading.Layout.maximumWidth))
                + (sessionToolBar.visible ? sessionToolBar.implicitWidth + spacing : 0)
                + spacing * 4
            spacing: Kirigami.Units.smallSpacing
            Kirigami.Theme.colorSet: Kirigami.Theme.Header
            ToolButton {
                id: fileListToggle
                objectName: "toggleFileList"
                text: window.fileListVisible ? qsTr("Hide file list") : qsTr("Show file list")
                Accessible.name: qsTr("Show file list")
                Accessible.role: Accessible.CheckBox
                icon.name: "sidebar-expand-left"
                display: AbstractButton.IconOnly
                checkable: true
                checked: window.fileListVisible
                onClicked: window.toggleFileList()
            }
            ToolButton {
                id: openRepositoryButton
                objectName: "openRepository"
                action: openRepositoryAction
                Accessible.name: qsTr("Open repository…")
                // The label shows only when it fits beside the other items and the full operation
                // text. Otherwise the icon stands alone, and then the operation text gives way.
                readonly property bool compact: headerRow.available - headerRow.fixedWidth
                    - Math.min(repositorySubtitle.implicitWidth, repositorySubtitle.Layout.maximumWidth)
                    < labelledOpen.implicitWidth
                display: compact ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
                Layout.minimumWidth: implicitWidth
                // A disabled button reports no hover, so the handler shows the reason.
                HoverHandler { id: openRepositoryHover }
                ToolTip.text: enabled ? text : text + "\n" + window.loader.openAnotherRefusal
                ToolTip.visible: openRepositoryHover.hovered && (compact || !enabled)
                ToolTip.delay: Kirigami.Units.toolTipDelay
                // Measures the labelled form, which the button takes when it fits.
                ToolButton {
                    id: labelledOpen
                    visible: false
                    text: openRepositoryAction.text
                    icon.name: openRepositoryAction.icon.name
                    display: AbstractButton.TextBesideIcon
                }
            }
            Kirigami.Separator {
                id: openRepositorySeparator
                Layout.fillHeight: true
            }
            PlainLabel {
                id: repositoryHeading
                objectName: "repositoryHeading"
                Layout.minimumWidth: Kirigami.Units.gridUnit * 5
                Layout.maximumWidth: Kirigami.Units.gridUnit * 12
                text: window.repositoryName || qsTr("Open conflict session")
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
                ToolTip.text: window.loader.repositoryRoot
                HoverHandler { id: repositoryHover }
                ToolTip.visible: repositoryHover.hovered && ToolTip.text.length > 0
            }
            PlainLabel {
                id: repositorySubtitle
                objectName: "repositorySubtitle"
                // It takes the room the open button leaves, and elides or hides when there is none.
                Layout.preferredWidth: Math.max(0, Math.min(implicitWidth, Layout.maximumWidth,
                    headerRow.available - headerRow.fixedWidth - openRepositoryButton.implicitWidth))
                Layout.maximumWidth: Kirigami.Units.gridUnit * 12
                Layout.minimumWidth: 0
                text: window.loader.operationDescription
                font: Kirigami.Theme.smallFont
                color: Kirigami.Theme.disabledTextColor
                elide: Text.ElideRight
            }
            MainToolBar {
                id: sessionToolBar
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: !window.loader.opening && window.files.totalFiles > 0
                navigator: window.navigator
                selectedFile: window.selectedFile
                onHandoffRequested: handoffDialog.open()
            }
        }
        footer: SessionFooter {
            visible: !window.loader.opening && window.files.totalFiles > 0
            files: window.files
            loader: window.loader
            navigator: window.navigator
            selectedFile: window.selectedFile
        }
        // Keep the panes' reading height when the work area needs vertical scrolling.
        Flickable {
            id: pageScroll
            objectName: "pageScroll"
            readonly property bool overflowing: contentHeight > height
            anchors.fill: parent
            clip: true
            contentWidth: width
            contentHeight: Math.max(height, pageContent.Layout.minimumHeight)
            boundsBehavior: Flickable.StopAtBounds
            // Mouse drags select text in the panes; the wheel and the scroll bar move the page.
            interactive: false
            ScrollBar.vertical: ScrollBar {
                id: pageScrollBar
                policy: pageScroll.overflowing ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            Kirigami.WheelHandler {
                target: pageScroll
            }
            ColumnLayout {
                id: pageContent
                width: pageScroll.width - (pageScroll.overflowing ? pageScrollBar.width : 0)
                height: pageScroll.contentHeight
                spacing: 0
                // While the repository opens, and while the session has no files to show. A failed
                // or unsupported open names itself; it never reads as an empty session.
                CenteredPlaceholder {
                    visible: window.loader.opening || window.files.totalFiles === 0
                    messageName: "sessionPlaceholder"
                    onPlainTextRequested: item => window.showPlainText(item)
                    iconName: window.loader.opening ? "" : window.sessionPlaceholderIcon(window.loader.startupState)
                    text: window.loader.opening ? qsTr("Opening the repository")
                        : window.sessionPlaceholderText(window.loader.startupState)
                    explanation: window.loader.detail
                    // A window that opened nothing still has a way forward.
                    helpfulAction: !window.loader.opening && [SessionLoader.StartupState.Error,
                        SessionLoader.StartupState.NoSession, SessionLoader.StartupState.Unsupported]
                        .includes(window.loader.startupState) ? openRepositoryAction : null
                    BusyIndicator {
                        Layout.alignment: Qt.AlignHCenter
                        running: window.loader.opening
                        visible: running
                    }
                }
                // Several recovery sessions with app edits match: nothing is
                // restored until the user picks one here.
                ColumnLayout {
                    objectName: "recoveryChoices"
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    visible: !window.loader.opening && window.loader.recoveryChoices.length > 0
                    PlainLabel {
                        Layout.fillWidth: true
                        text: qsTr("Choose the recovery session to restore. The other sessions are set aside, not deleted.")
                        wrapMode: Text.Wrap
                        font.bold: true
                    }
                    Repeater {
                        model: window.loader.recoveryChoices
                        delegate: RowLayout {
                            id: recoveryChoice
                            required property var modelData
                            Layout.fillWidth: true
                            PlainLabel {
                                objectName: "recoveryChoiceText-" + recoveryChoice.modelData.session
                                Layout.fillWidth: true
                                text: qsTr("Session %1, last changed %2\nEdited files: %3")
                                    .arg(recoveryChoice.modelData.session).arg(recoveryChoice.modelData.lastChanged)
                                    .arg(recoveryChoice.modelData.paths.join(qsTr(", ")))
                                wrapMode: Text.Wrap
                            }
                            Button {
                                objectName: "recoveryChoice-" + recoveryChoice.modelData.session
                                text: qsTr("Restore this session")
                                onClicked: window.loader.chooseRecoverySession(recoveryChoice.modelData.session)
                            }
                        }
                    }
                }
                PlainInlineMessage {
                    objectName: "inventoryWarning"
                    onPlainTextRequested: item => window.showPlainText(item)
                    Accessible.name: qsTr("Session warning")
                    Layout.fillWidth: true
                    visible: !window.loader.opening
                        && window.files.outsideAppFiles > 0
                        && window.files.resolvedFiles + window.files.outsideAppFiles === window.files.totalFiles
                    type: Kirigami.MessageType.Warning
                    text: qsTr("Supported text work is complete. %n file(s) remain to handle outside the app.", "",
                        window.files.outsideAppFiles)
                }
                SplitView {
                    id: workSplit
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    // A SplitView has no minimum of its own; the page scrolls once the work area reaches its minimum.
                    Layout.minimumHeight: workArea.Layout.minimumHeight
                    visible: !window.loader.opening && window.files.totalFiles > 0
                    FileList {
                        id: fileListPane
                        visible: window.fileListVisible
                        SplitView.preferredWidth: Kirigami.Units.gridUnit * 14
                            + Kirigami.Units.largeSpacing + Kirigami.Units.smallSpacing / 2
                        SplitView.minimumWidth: Kirigami.Units.gridUnit * 8
                        SplitView.maximumWidth: Math.max(SplitView.minimumWidth, workSplit.width / 2)
                        files: window.files
                        selection: window.selection
                        headerHeight: fileToolBar.height
                        rowDelegate: FileRow {
                            id: fileRow
                            selection: window.selection
                            // A refused selection, as while an input method composes,
                            // leaves the list on the selected row.
                            onClicked: {
                                if (window.selection.select(fileRow.fileId))
                                    fileListPane.currentIndex = fileRow.index;
                            }
                        }
                    }
                    ColumnLayout {
                        id: workArea
                        SplitView.fillWidth: true
                        spacing: 0
                        FileToolBar {
                            id: fileToolBar
                            edits: resultEdits
                            commands: window.commands
                            selectedFile: window.selectedFile
                            composing: comparison.inputMethodComposing
                            onSearchRequested: comparison.openSearch()
                            onNonConflictingChosen: scope => window.chooseNonConflicting(scope)
                            onWholeFileChosen: side => window.chooseWholeFile(side)
                            onDiscardToStagedChosen: discardStagedDialog.ask(window.selectedFile.fileId,
                                window.selectedFile.currentRevision)
                        }
                        // Explain the selected-file handoff; keep the exact diagnostic inspectable.
                        CenteredPlaceholder {
                            visible: window.selectedFile.fileId.length > 0 && !window.supportedSelection
                            messageName: "selectedProblem"
                            viewBackground: true
                            onPlainTextRequested: item => window.showPlainText(item)
                            iconName: window.selectedFile.support === FileStates.SupportKind.OutsideApp
                                ? window.selectedFile.mimeIcon : window.selectedFile.statusIcon
                            text: window.selectedFile.support === FileStates.SupportKind.LargeFile
                                ? qsTr("The file is over %1 lines").arg(window.files.largeFileLines)
                                : window.selectedFile.support === FileStates.SupportKind.Unreadable ? qsTr("Could not load this file")
                                : window.binarySelection ? qsTr("Binary files are resolved outside Branch Truce")
                                : qsTr("This file must be resolved outside Branch Truce")
                            explanation: window.selectedProblemExplanation()
                            helpfulAction: window.selectedFile.support === FileStates.SupportKind.LargeFile
                                ? loadLargeFileAction : selectedDetailsAction
                        }
                        Repeater {
                            model: FileNotices {
                                commands: window.commands
                                feedback: window.feedback
                                mergetool: window.mergetool
                                selectedFile: window.selectedFile
                                supportedSelection: window.supportedSelection
                                composing: comparison.inputMethodComposing
                                onPlainTextRequested: item => window.showPlainText(item)
                                onFirstMarkerShown: {
                                    comparison.revealCursorLine()
                                    comparison.editorNamed("result").forceActiveFocus()
                                }
                            }
                        }
                        // Why the region choices are missing from the gutters, while they are shown.
                        PlainInlineMessage {
                            objectName: "choiceNotice"
                            Layout.fillWidth: true
                            onPlainTextRequested: item => window.showPlainText(item)
                            type: Kirigami.MessageType.Information
                            visible: window.supportedSelection && fileToolBar.showSourceChoices
                                && !!window.selectedFile.comparison.choiceNotice
                            text: window.selectedFile.comparison.choiceNotice || ""
                        }
                        ComparisonView {
                            id: comparison
                            edits: resultEdits
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: window.supportedSelection
                            editorAdapter: window.editor
                            navigator: window.navigator
                            loader: window.loader
                            file: window.selectedFile
                            showMarkers: fileToolBar.showMarkers
                            wrapLines: fileToolBar.wrapLines
                            showWhitespace: fileToolBar.showWhitespace
                            showEarlier: fileToolBar.showEarlier
                            showChoices: fileToolBar.showSourceChoices
                            onMarkersRevealed: fileToolBar.showMarkers = true
                            onChoiceChosen: (target, action) => window.choose(target, action)
                        }
                    }
                }
            }
        }
    }
}

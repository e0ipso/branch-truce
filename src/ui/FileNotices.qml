// The selected file's notices and recovery buttons: messages, Git staging and mergetool state,
// resolution confirmation and retries for input that recovery could not keep.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Layouts
import QtQml.Models
import org.kde.kirigami as Kirigami

// An object model, not a column: a Repeater places these items straight into the work area's
// layout, which spaces them and shares its height with the pending-input pane as before. A
// wrapping column would take a spacing and a share of the height even with nothing to show.
ObjectModel {
    id: fileNotices
    required property FileCommands commands
    required property CommandFeedback feedback
    required property MergetoolStatus mergetool
    required property SelectedFile selectedFile
    required property bool supportedSelection
    // True while an input method composes text that the result has not acknowledged.
    required property bool composing
    // Git waits on the selected path, and mergetoolHolding says so.
    readonly property bool mergetoolHoldingShown: fileNotices.mergetool.waiting
        || (fileNotices.mergetool.waitingUnassigned && !fileNotices.supportedSelection)
    // Asks the owner to set plain text on a message and each label inside it, once they exist.
    signal plainTextRequested(item: Item)
    // Emitted once the result's cursor is on the first conflict marker, so the view can show it.
    signal firstMarkerShown()
    PlainInlineMessage {
        objectName: "recoveryProblem"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        Layout.fillWidth: true
        visible: !!fileNotices.selectedFile.recoveryError || !!fileNotices.selectedFile.pendingInput
        type: Kirigami.MessageType.Error
        text: fileNotices.selectedFile.recoveryError || qsTr("Pending input needs recovery.")
        actions: [
            NamedAction { controlName: "retryRecovery"; text: qsTr("Retry keeping pending input"); visible: !!fileNotices.selectedFile.pendingInput && fileNotices.selectedFile.recoveryState !== FileStates.RecoveryState.SaveFailed; onTriggered: fileNotices.commands.retryPendingRecovery(fileNotices.selectedFile.fileId) },
            NamedAction { controlName: "retrySave"; text: qsTr("Retry Save"); visible: fileNotices.selectedFile.recoveryState === FileStates.RecoveryState.SaveFailed; onTriggered: fileNotices.commands.retryPendingRecovery(fileNotices.selectedFile.fileId) }
        ]
    }
    PlainInlineMessage {
        objectName: "commandMessage"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        type: Kirigami.MessageType.Information
        icon.name: "dialog-information"
        Layout.fillWidth: true
        // A message about the selected file's wait would repeat mergetoolHolding.
        visible: fileNotices.feedback.message.length > 0 && !fileNotices.commands.resolutionConfirmation
            && !(fileNotices.mergetoolHoldingShown && fileNotices.feedback.subjectFileId === fileNotices.selectedFile.fileId)
        text: fileNotices.feedback.message
        actions: [
            Kirigami.Action {
                objectName: "showFirstMarker"
                text: qsTr("Go to line %1").arg(fileNotices.feedback.markerBlocker.line || 0)
                icon.name: "go-jump"
                visible: !!fileNotices.feedback.markerBlocker.line
                onTriggered: {
                    if (fileNotices.commands.showFirstMarker())
                        fileNotices.firstMarkerShown()
                }
            }
        ]
    }
    PlainInlineMessage {
        objectName: "fileFailureNotice"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        Layout.fillWidth: true
        visible: fileNotices.selectedFile.statusKind === FileStates.StatusKind.WriteFailed
            || (fileNotices.selectedFile.statusKind === FileStates.StatusKind.WrittenUnresolved
                && fileNotices.mergetool.parentStagingPath.length === 0)
        type: Kirigami.MessageType.Error
        text: fileNotices.selectedFile.status
        // Offered only when the write failed because the repository file changed.
        actions: [NamedAction { controlName: "reloadDestination"; text: qsTr("Reload the repository file and retry"); visible: fileNotices.commands.destinationReloadable; enabled: !fileNotices.commands.resolutionBusy && !fileNotices.composing; onTriggered: fileNotices.commands.reloadDestination(fileNotices.selectedFile.fileId, fileNotices.selectedFile.currentRevision) }]
    }
    PlainInlineMessage {
        objectName: "staleStagedNotice"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        Layout.fillWidth: true
        visible: !!fileNotices.selectedFile.progress && !!fileNotices.selectedFile.progress.earlierResolved
        type: Kirigami.MessageType.Warning
        text: qsTr("Earlier result staged; current draft not applied")
    }
    PlainInlineMessage {
        objectName: "parentStagingState"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        type: Kirigami.MessageType.Warning
        icon.name: "vcs-locally-modified"
        Layout.fillWidth: true
        visible: fileNotices.mergetool.parentStagingPath.length > 0
        text: (fileNotices.mergetool.parentStagingUnknown
               ? qsTr("Written, unresolved. Git has not staged %1 yet. Check Git staging once git mergetool is done.")
               : qsTr("Written, unresolved. Waiting for Git to stage %1.")).arg(fileNotices.mergetool.parentStagingPath)
        actions: [NamedAction { controlName: "recheckParentStaging"; text: qsTr("Check Git staging"); enabled: !fileNotices.commands.resolutionBusy; onTriggered: fileNotices.mergetool.recheckParentAcknowledgment() }]
    }
    // A path held back from editing cannot take Git's wait yet, but Leave still releases Git.
    PlainInlineMessage {
        objectName: "mergetoolHolding"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        type: Kirigami.MessageType.Information
        icon.name: "vcs-conflicting"
        Layout.fillWidth: true
        visible: fileNotices.mergetoolHoldingShown
        text: fileNotices.mergetool.waiting
            ? qsTr("Git is waiting on this path. Mark resolved hands it back. Leave keeps the draft and returns the original file.")
            : fileNotices.selectedFile.support === FileStates.SupportKind.LargeFile
            ? qsTr("Git is waiting on this path. Load the large file to resolve it. Leave keeps the draft and returns the original file.")
            : qsTr("Git is waiting on this path, but Branch Truce cannot resolve it. Leave returns the original file to Git unresolved.")
        actions: [NamedAction { controlName: "leaveMergetool"; text: qsTr("Leave unresolved"); enabled: !fileNotices.commands.resolutionBusy; onTriggered: fileNotices.mergetool.leave() }]
    }
    // A path whose result Git already staged is not waiting for a launch, and neither is a path
    // Git launched that waits for an earlier hand-back.
    PlainInlineMessage {
        objectName: "mergetoolWait"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        type: Kirigami.MessageType.Warning
        icon.name: "chronometer"
        Layout.fillWidth: true
        visible: fileNotices.mergetool.parentSessionActive && !fileNotices.mergetool.waiting
                 && !fileNotices.mergetool.waitingUnassigned
                 && fileNotices.mergetool.parentStagingPath.length === 0 && fileNotices.supportedSelection
                 && !fileNotices.selectedFile.resolved
                 && !(fileNotices.selectedFile.progress && fileNotices.selectedFile.progress.earlierResolved)
        text: qsTr("Waiting for Git to launch this path. It is not resolved.")
    }
    PlainInlineMessage {
        objectName: "parentSessionNotice"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        Layout.fillWidth: true
        visible: fileNotices.mergetool.canEndParentSession
        text: qsTr("The parent Git session can be finished.")
        actions: [NamedAction { controlName: "endParentSession"; text: qsTr("Parent Git is finished"); onTriggered: fileNotices.mergetool.endParentSession() }]
    }
    // Derived from the current revision: an undo that reopens a choice hides it again. It is
    // not review, and Git still sees the conflict until Mark resolved.
    PlainInlineMessage {
        objectName: "settledNotice"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        Layout.fillWidth: true
        type: Kirigami.MessageType.Positive
        icon.name: "checkmark"
        visible: fileNotices.supportedSelection
            && !!fileNotices.selectedFile.progress && !!fileNotices.selectedFile.progress.settled
            && !fileNotices.commands.resolutionConfirmation
        text: qsTr("Every choice is decided and no conflict markers remain. Review the result, then Mark resolved to write it and resolve the file in Git.")
    }
    PlainInlineMessage {
        objectName: "resolutionNotice"
        onPlainTextRequested: item => fileNotices.plainTextRequested(item)
        Layout.fillWidth: true
        type: Kirigami.MessageType.Warning
        visible: fileNotices.commands.resolutionConfirmation
            && fileNotices.commands.resolutionFileId === fileNotices.selectedFile.fileId
            && fileNotices.commands.resolutionRevision === fileNotices.selectedFile.currentRevision
        text: fileNotices.feedback.message
        actions: [
            NamedAction { controlName: "confirmResolution"; text: qsTr("Confirm resolution"); enabled: !fileNotices.commands.resolutionBusy && !fileNotices.composing; onTriggered: fileNotices.commands.markResolved(fileNotices.selectedFile.fileId, fileNotices.selectedFile.currentRevision, true) },
            NamedAction { controlName: "cancelResolution"; text: qsTr("Cancel"); onTriggered: fileNotices.commands.cancelResolution() }
        ]
    }
    SnapshotPane {
        visible: !!fileNotices.selectedFile.pendingInput && fileNotices.selectedFile.recoveryState !== FileStates.RecoveryState.SaveFailed
        paneName: "pendingInput"
        paneTitle: qsTr("Pending input · not acknowledged")
        paneText: fileNotices.selectedFile.pendingText || ""
    }
}

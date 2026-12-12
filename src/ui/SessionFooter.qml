// The session footer shows resolved-file progress, outside-app work, the navigation position
// and captured file facts.
pragma ComponentBehavior: Bound
import QtQuick
import BranchTruce.App
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Rectangle {
    id: sessionFooter
    objectName: "sessionFooter"
    required property SessionModel files
    required property SessionLoader loader
    required property FileNavigator navigator
    required property SelectedFile selectedFile
    Layout.fillWidth: true
    implicitHeight: contents.implicitHeight
    Kirigami.Theme.colorSet: Kirigami.Theme.Header
    Kirigami.Theme.inherit: false
    color: Kirigami.Theme.backgroundColor
    ColumnLayout {
        id: contents
        anchors.fill: parent
        spacing: 0
        Kirigami.Separator { Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.mediumSpacing
            Layout.leftMargin: Kirigami.Units.largeSpacing + Kirigami.Units.mediumSpacing
            Layout.rightMargin: Layout.leftMargin
            spacing: Kirigami.Units.largeSpacing
            PlainLabel {
                id: workflowStatus
                objectName: "workflowStatus"
                text: qsTr("%1 of %n file(s) resolved", "", sessionFooter.files.totalFiles)
                    .arg(sessionFooter.files.resolvedFiles)
                font: Kirigami.Theme.smallFont
                color: Kirigami.Theme.textColor
                Accessible.description: sessionFooter.loader.workflow
                HoverHandler { id: progressHover }
                ToolTip.text: sessionFooter.loader.workflow
                ToolTip.visible: progressHover.hovered && ToolTip.text.length > 0
            }
            ProgressBar {
                id: progress
                visible: sessionFooter.width > Kirigami.Units.gridUnit * 40
                // The bar repeats the resolved count beside it, so it carries the same words.
                Accessible.name: workflowStatus.text
                Layout.preferredWidth: Kirigami.Units.gridUnit * 5
                // Desktop-style insets otherwise make this the tallest footer item.
                implicitHeight: Kirigami.Units.smallSpacing
                topInset: 0
                bottomInset: 0
                from: 0; to: Math.max(1, sessionFooter.files.totalFiles)
                value: sessionFooter.files.resolvedFiles
                // One segment per file in short queues. A continuous meter bounds
                // the work and keeps exact proportions in large repositories.
                readonly property int segments: to <= 12 ? to : 1
                padding: 0
                background: null
                contentItem: Row {
                    id: meter
                    spacing: Kirigami.Units.smallSpacing / 2
                    Repeater {
                        model: progress.segments
                        delegate: Rectangle {
                            id: segment
                            required property int index
                            width: (meter.width + meter.spacing) / progress.segments - meter.spacing
                            height: meter.height
                            radius: height / 2
                            color: Qt.alpha(Kirigami.Theme.disabledTextColor, 0.3)
                            Rectangle {
                                width: parent.width * Math.min(1, Math.max(0,
                                    progress.position * progress.segments - segment.index))
                                height: parent.height
                                radius: parent.radius
                                color: Kirigami.Theme.positiveTextColor
                            }
                        }
                    }
                }
            }
            Kirigami.Separator {
                visible: sessionFooter.files.outsideAppFiles > 0
                Layout.fillHeight: true
            }
            Kirigami.Icon {
                visible: sessionFooter.files.outsideAppFiles > 0
                source: "dialog-warning"
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
            }
            PlainLabel {
                objectName: "outsideAppCount"
                visible: sessionFooter.files.outsideAppFiles > 0
                text: qsTr("%n file(s) to handle outside the app", "", sessionFooter.files.outsideAppFiles)
                font: Kirigami.Theme.smallFont
                color: Kirigami.Theme.neutralTextColor
            }
            PlainLabel {
                id: navigationTarget
                objectName: "navigationTarget"
                // The position takes the free space and elides first, so it never pushes other items out.
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: !sessionFooter.loader.opening && text.length > 0
                text: sessionFooter.navigator.target.label || ""
                font: Kirigami.Theme.smallFont
                color: Kirigami.Theme.disabledTextColor
            }
            Item {
                visible: !navigationTarget.visible
                Layout.fillWidth: true
            }
            PlainLabel {
                objectName: "fileFacts"
                Layout.maximumWidth: sessionFooter.width / 3
                visible: sessionFooter.width > Kirigami.Units.gridUnit * 55
                text: {
                    // Launch facts describe the captured file, not unsaved buffer bytes.
                    const file = sessionFooter.selectedFile
                    const facts = [file.formatDescription, file.mimeDescription].filter(value => value.length > 0)
                    if (!file.supported) {
                        if (facts.length === 0)
                            facts.push(qsTr("Unknown type"))
                        const size = sessionFooter.loader.launchSizeText(file.fileId)
                        if (size.length > 0)
                            facts.push(size)
                    }
                    return facts.join(" · ")
                }
                font: Kirigami.Theme.smallFont
                color: Kirigami.Theme.disabledTextColor
                elide: Text.ElideRight
            }
        }
    }
}

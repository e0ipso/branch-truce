// A file list row: a status icon, file name and directory, and one status line.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ItemDelegate {
    id: row
    required property int index
    required property string fileId
    required property int support
    required property string path
    required property string statusIcon
    required property string statusLine
    required property bool resolved
    required property string summary
    required property Selection selection
    readonly property bool current: fileId === row.selection.fileId
    readonly property real plateHorizontalPadding: Kirigami.Units.largeSpacing
    readonly property real plateVerticalPadding: Kirigami.Units.largeSpacing
    readonly property real iconTextGap: Kirigami.Units.largeSpacing
    // The list supplies both outer insets. The control fills those bounds so
    // its background, pointer target and focus frame share the same plate.
    width: ListView.view.width
    leftPadding: plateHorizontalPadding
    rightPadding: plateHorizontalPadding
    topPadding: plateVerticalPadding
    bottomPadding: plateVerticalPadding
    // Native styles may otherwise inset the background again or pad the last row differently.
    leftInset: 0
    rightInset: 0
    topInset: 0
    bottomInset: 0
    // The custom plain labels render the path. Native styles may retain an
    // unused auto-text label, so keep their backing text empty.
    text: ""
    Accessible.name: row.path
    property string subtitle: row.statusLine
    Accessible.description: row.summary
    icon.name: row.statusIcon
    highlighted: current
    // The style's shared tooltip fades out after the pointer leaves its row. Opened below a row
    // near the top of the list, it covers the next rows and takes their clicks while it fades,
    // so each row shows its own tooltip, which closes as soon as the row loses the pointer.
    ToolTip.visible: false
    // It holds the summary, which the row does not show, and a status line the row elides.
    PlainToolTip {
        literalText: row.path + "\n\n" + (subtitleLabel.truncated ? row.subtitle + "\n\n" : "") + row.summary
        visible: row.hovered
        delay: Kirigami.Units.toolTipDelay
        exit: null

    }
    Keys.onReturnPressed: row.clicked()
    Keys.onEnterPressed: row.clicked()
    // One line each, so a path or a status never breaks inside a word.
    contentItem: RowLayout {
        spacing: row.iconTextGap
        clip: true
        Kirigami.Icon {
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
            Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
            source: row.icon.name
            Accessible.ignored: true
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing / 2
            Item {
                id: pathLine
                Layout.fillWidth: true
                implicitHeight: Math.max(titleLabel.implicitHeight, directoryLabel.implicitHeight)
                PlainLabel {
                    id: titleLabel
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, pathLine.width)
                    text: row.path.split("/").pop() || row.path
                    wrapMode: Text.NoWrap
                    maximumLineCount: 1
                    elide: Text.ElideMiddle
                    font.weight: row.current ? Font.DemiBold : Font.Normal
                }
                PlainLabel {
                    id: directoryLabel
                    anchors.baseline: titleLabel.baseline
                    x: titleLabel.width + Kirigami.Units.smallSpacing
                    // The basename takes its natural width first; the directory uses only the remainder.
                    width: Math.min(implicitWidth, Math.max(0, pathLine.width - x))
                    visible: row.path.lastIndexOf("/") >= 0
                    text: row.path.slice(0, row.path.lastIndexOf("/"))
                    wrapMode: Text.NoWrap
                    maximumLineCount: 1
                    elide: Text.ElideMiddle
                    font: Kirigami.Theme.smallFont
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.65)
                }
            }
            PlainLabel {
                id: subtitleLabel
                Layout.fillWidth: true
                text: row.subtitle
                wrapMode: Text.NoWrap
                maximumLineCount: 1
                elide: Text.ElideRight
                font: Kirigami.Theme.smallFont
                color: row.resolved ? Kirigami.Theme.positiveTextColor
                    : row.support !== FileStates.SupportKind.Supported ? Kirigami.Theme.neutralTextColor
                    : Qt.alpha(Kirigami.Theme.textColor, 0.75)
            }
        }

    }
    background: Rectangle {
        radius: Kirigami.Units.cornerRadius * 2
        color: row.current ? Qt.alpha(Kirigami.Theme.highlightColor, row.hovered ? 0.25 : 0.17)
            : row.hovered ? Qt.alpha(Kirigami.Theme.hoverColor, 0.1) : "transparent"
        Rectangle {
            visible: row.current
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: Kirigami.Units.smallSpacing
            height: parent.height - 2 * row.plateVerticalPadding
            radius: width / 2
            color: Kirigami.Theme.highlightColor
        }
        border.width: row.activeFocus ? 1 : 0
        border.color: Kirigami.Theme.focusColor
    }
}

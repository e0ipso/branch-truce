// One aligned header for a comparison pane, with a literal title and identity.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Rectangle {
    id: header
    property string title: ""
    property string titleName: ""
    property string identity: ""
    property string identityName: ""
    property string description: ""
    property string identityRole: ""
    property string identityHash: ""
    required property string pane
    readonly property bool result: pane === "result"
    readonly property bool sourcePane: pane === "stage2" || pane === "stage3"
    readonly property color accent: DiffStyle.sideColor(pane === "stage2", header)
    readonly property color secondaryText: Qt.alpha(Kirigami.Theme.textColor, 0.75)
    readonly property real sideInset: Kirigami.Units.largeSpacing + Kirigami.Units.smallSpacing
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false
    // Reserve both native font heights even when the identity has no hash.
    implicitHeight: heading.implicitHeight + Math.max(identityMetrics.height, roleMetrics.height)
        + Kirigami.Units.largeSpacing * 2 + separator.height
    color: sourcePane ? Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(accent, 0.1))
        : Kirigami.Theme.alternateBackgroundColor
    FontMetrics {
        id: identityMetrics
        font: Kirigami.Theme.fixedWidthFont
    }

    FontMetrics { id: roleMetrics; font: Kirigami.Theme.smallFont }

    // The two tracks point into the editable pane, in the same order as the choice buttons.
    component Track: RowLayout {
        id: track
        required property bool fromLeft
        readonly property color tone: DiffStyle.sideColor(fromLeft, header)
        spacing: 0
        layoutDirection: fromLeft ? Qt.LeftToRight : Qt.RightToLeft
        visible: header.result && width >= Kirigami.Units.gridUnit * 2
        Rectangle {
            implicitWidth: Kirigami.Units.largeSpacing
            implicitHeight: implicitWidth
            radius: width / 2
            color: header.color
            border.width: Kirigami.Units.smallSpacing / 2
            border.color: track.tone
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: Kirigami.Units.smallSpacing / 2
            color: Qt.alpha(track.tone, 0.55)
        }
        Kirigami.Icon {
            readonly property string iconName: track.fromLeft ? "arrow-right" : "arrow-left"
            source: iconName
            color: track.tone
            implicitWidth: Kirigami.Units.iconSizes.small
            implicitHeight: implicitWidth
            Accessible.ignored: true
        }
    }
    Track {
        fromLeft: true
        anchors.left: parent.left
        anchors.leftMargin: header.sideInset
        anchors.right: labels.left
        anchors.rightMargin: header.sideInset
        anchors.verticalCenter: parent.verticalCenter
    }
    Track {
        fromLeft: false
        anchors.right: parent.right
        anchors.rightMargin: header.sideInset
        anchors.left: labels.right
        anchors.leftMargin: header.sideInset
        anchors.verticalCenter: parent.verticalCenter
    }
    Kirigami.Icon {
        id: branch
        readonly property string iconName: "vcs-branch"
        source: iconName
        color: header.accent
        visible: header.sourcePane && header.width >= Kirigami.Units.gridUnit * 12
        anchors.left: parent.left
        anchors.leftMargin: header.sideInset
        anchors.verticalCenter: parent.verticalCenter
        implicitWidth: Kirigami.Units.iconSizes.smallMedium
        implicitHeight: implicitWidth
        Accessible.ignored: true
    }
    Column {
        id: labels
        readonly property real inset: header.sideInset + (branch.visible ? branch.width + Kirigami.Units.largeSpacing : 0)
        anchors.left: parent.left
        anchors.leftMargin: header.result ? Math.round((header.width - width) / 2) : inset
        width: Math.max(0, Math.min(header.width - inset - header.sideInset,
            header.result ? Math.ceil(Math.max(paneTitle.implicitWidth, identityLabel.implicitWidth)) : header.width))
        anchors.verticalCenter: parent.verticalCenter
        Kirigami.Heading {
            id: heading
            level: 5
            type: Kirigami.Heading.Type.Primary
            width: labels.width
            text: " "
            PlainLabel {
                id: paneTitle
                objectName: header.titleName
                anchors.fill: parent
                text: header.title
                font: heading.font
                horizontalAlignment: header.result ? Text.AlignHCenter : Text.AlignLeft
                Accessible.description: header.description
            }
        }
        RowLayout {
            id: identityLabel
            objectName: header.identityName
            visible: header.identity.length > 0
            // Keep one complete literal identity on the existing locator and
            // accessible node, even though its visible fonts are segmented.
            readonly property string text: header.identity
            readonly property bool truncated: roleText.truncated || hashText.truncated
            baselineOffset: Math.max(roleText.visible ? roleText.baselineOffset : 0,
                hashText.visible ? hashText.baselineOffset : 0)
            spacing: 0
            width: Math.min(labels.width, implicitWidth)
            x: header.result ? Math.round((labels.width - width) / 2) : 0
            Accessible.role: Accessible.StaticText
            Accessible.ignored: false
            Accessible.name: text
            Accessible.description: header.description
            HoverHandler { id: identityHover }
            PlainToolTip {
                id: identityToolTip
                objectName: header.identityName.length > 0 ? header.identityName + "ToolTip" : ""
                literalText: identityLabel.text + (header.description.length > 0 ? "\n" + header.description : "")
                visible: identityHover.hovered && identityLabel.truncated
                delay: Kirigami.Units.toolTipDelay
            }
            PlainLabel {
                id: roleText
                objectName: header.identityName.length > 0 ? header.identityName + "Role" : ""
                text: header.identityHash.length > 0 ? header.identityRole : header.identity
                visible: text.length > 0
                Layout.alignment: Qt.AlignBaseline
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                // Layouts round allocated widths to pixels. Reserve the whole
                // text width so rounding cannot elide a fitting identity.
                Layout.preferredWidth: Math.ceil(implicitWidth)
                Layout.maximumWidth: Math.ceil(implicitWidth)
                font: Kirigami.Theme.smallFont
                color: header.secondaryText
                Accessible.ignored: true
                ToolTip.visible: false
            }
            PlainLabel {
                text: qsTr(" · ")
                visible: roleText.visible && hashText.visible
                Layout.alignment: Qt.AlignBaseline
                font: Kirigami.Theme.smallFont
                color: header.secondaryText
                Accessible.ignored: true
            }
            PlainLabel {
                id: hashText
                objectName: header.identityName.length > 0 ? header.identityName + "Hash" : ""
                text: header.identityHash
                visible: text.length > 0
                Layout.alignment: Qt.AlignBaseline
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: Math.ceil(implicitWidth)
                Layout.maximumWidth: Math.ceil(implicitWidth)
                font: Kirigami.Theme.fixedWidthFont
                elide: Text.ElideMiddle
                color: header.secondaryText
                Accessible.ignored: true
                ToolTip.visible: false
            }
        }
    }
    Kirigami.Separator {
        id: separator
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
    }
}

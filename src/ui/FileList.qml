// The session's file list on a view background, kept scrolled to the selected file.
pragma ComponentBehavior: Bound

import QtQuick
import BranchTruce.App
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Rectangle {
    id: fileListPane
    required property SessionModel files
    required property Selection selection
    // Builds one row from the model's roles.
    required property Component rowDelegate
    property alias currentIndex: fileList.currentIndex
    property real headerHeight: Kirigami.Units.gridUnit * 2
    readonly property real headerLeadingPadding: Kirigami.Units.largeSpacing + Kirigami.Units.mediumSpacing
    readonly property real headerTrailingPadding: Kirigami.Units.largeSpacing + Kirigami.Units.smallSpacing / 2
    readonly property real rowSpacing: Kirigami.Units.smallSpacing
    readonly property real listVerticalPadding: Kirigami.Units.smallSpacing + rowSpacing / 2
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    Kirigami.Theme.inherit: false
    color: Kirigami.Theme.alternateBackgroundColor
    RowLayout {
        id: listHeading
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: fileListPane.headerLeadingPadding
        anchors.rightMargin: fileListPane.headerTrailingPadding
        spacing: Kirigami.Units.largeSpacing
        height: Math.max(0, fileListPane.headerHeight - listSeparator.height)
        Kirigami.Heading {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            level: 5
            type: Kirigami.Heading.Type.Primary
            text: qsTr("Conflicted files")
            elide: Text.ElideRight
        }
        Pill { text: String(fileListPane.files.totalFiles) }
    }
    Kirigami.Separator { id: listSeparator; anchors.top: listHeading.bottom; anchors.left: parent.left; anchors.right: parent.right }
    ListView {
        id: fileList
        objectName: "fileList"
        Accessible.name: qsTr("File list")
        anchors.top: listSeparator.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        // ListView owns delegate x, so place the outer plate inset here.
        anchors.leftMargin: Kirigami.Units.largeSpacing
        anchors.rightMargin: Kirigami.Units.largeSpacing
        topMargin: fileListPane.listVerticalPadding
        bottomMargin: fileListPane.listVerticalPadding
        spacing: fileListPane.rowSpacing
        activeFocusOnTab: true
        keyNavigationEnabled: true
        clip: true
        model: fileListPane.files
        currentIndex: 0
        function revealSelection(): void {
            const row = fileListPane.selection.row()
            if (row < 0 || row >= count)
                return
            currentIndex = row
            positionViewAtIndex(row, ListView.Contain)
        }
        Component.onCompleted: revealSelection()
        Connections {
            target: fileListPane.selection
            function onChanged(): void {
                fileList.revealSelection()
            }
        }
        // Publishing or restoring a file moves its row.
        Connections {
            target: fileListPane.files
            function onSummaryChanged(): void {
                fileList.revealSelection()
            }
        }
        delegate: fileListPane.rowDelegate
        ScrollBar.vertical: ScrollBar {}
    }
}

import QtQuick
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import Logos.Icons

LogosFrame {
    id: root

    backgroundColor: Theme.palette.backgroundSecondary
    borderColor: "transparent"
    radius: Theme.spacing.radiusLarge

    implicitWidth: 300
    implicitHeight: 120
    padding: isUploading || isDone ? 0 : Theme.spacing.medium

    property bool running: false
    property real totalBytes: 0
    property real uploadedBytes: 0
    property string uploadedCid: ""
    property bool active: false
    readonly property int uploadProgress: {
        if (totalBytes <= 0)
            return active ? 10 : 0
        return Math.min(Math.round(uploadedBytes / totalBytes * 100), 100)
    }
    readonly property bool isUploading: active && uploadProgress < 100
    readonly property bool isDone: uploadedCid !== ""

    signal uploadRequested

    function beginUpload(total) {
        root.totalBytes = total || 0
        root.uploadedBytes = 0
        root.uploadedCid = ""
        root.active = true
    }

    function updateProgress(bytes, total) {
        root.uploadedBytes = bytes || 0
        if (total && total > 0)
            root.totalBytes = total
    }

    function finishUpload(cid) {
        root.active = false
        root.uploadedBytes = root.totalBytes
        root.uploadedCid = cid || ""
    }

    function reset() {
        root.totalBytes = 0
        root.uploadedBytes = 0
        root.uploadedCid = ""
        root.active = false
    }

    ColumnLayout {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: uploadBottomTitle.top
        visible: !root.isUploading && !root.isDone
        opacity: root.running ? 1.0 : 0.4

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Theme.spacing.radiusLarge
            color: Theme.palette.backgroundBlack
            border.color: Theme.palette.borderDark
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.margins: Theme.spacing.small

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacing.tiny

                    RowLayout {
                        LogosText { text: "Click to"; color: Theme.palette.text }
                        LogosText { text: "browse"; color: Theme.palette.primary }
                    }
                    LogosText {
                        text: "Sandboxed chunked upload"
                        color: Theme.palette.textMuted
                        font.pixelSize: Theme.typography.secondaryText
                    }
                }

                LogosIcon {
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 36
                    source: Qt.resolvedUrl("assets/folder-upload-line.svg")
                    color: Theme.palette.textTertiary
                }
            }

            MouseArea {
                anchors.fill: parent
                enabled: root.running
                cursorShape: Qt.PointingHandCursor
                onClicked: root.uploadRequested()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacing.medium
        visible: root.isUploading || root.isDone
        spacing: Theme.spacing.small

        ColumnLayout {
            Layout.fillWidth: true
            LogosText {
                text: root.isDone ? "Upload complete" : ("Uploading " + root.uploadProgress + "%")
                color: Theme.palette.text
                font.weight: Theme.typography.weightBold
            }
            LogosText {
                text: root.isDone ? root.uploadedCid : (root.uploadedBytes + " / " + root.totalBytes + " B")
                color: Theme.palette.textSecondary
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
        }

        LogosButton {
            visible: root.isDone
            text: "Done"
            compact: true
            onClicked: root.reset()
        }
    }

    BottomTitle {
        id: uploadBottomTitle
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        title: "Upload"
        visible: !root.isUploading && !root.isDone
        color: Theme.palette.textSecondary
        hasSeparator: false
    }
}

import QtQuick
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import "Utils.js" as Utils

LogosFrame {
    id: root
    objectName: "downloadWidget"

    backgroundColor: Theme.palette.backgroundSecondary
    borderColor: "transparent"
    radius: Theme.spacing.radiusLarge

    implicitWidth: 300
    implicitHeight: 160

    property var transfersModel: null
    property int modelRev: 0

    Connections {
        target: root.transfersModel
        ignoreUnknownSignals: true
        function onDataChanged() { root.modelRev++ }
        function onRowsInserted() { root.modelRev++ }
        function onRowsRemoved() { root.modelRev++ }
        function onModelReset() { root.modelRev++ }
    }

    readonly property var latestTransfer: {
        void root.modelRev
        return transfersModel && transfersModel.count > 0 ? transfersModel.get(0) : null
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.spacing.small

        LogosText {
            text: "Recent Transfers"
            font.pixelSize: Theme.typography.subtitleText
            font.weight: Theme.typography.weightBold
            color: Theme.palette.text
        }

        LogosText {
            visible: !root.latestTransfer
            Layout.fillWidth: true
            Layout.fillHeight: true
            text: "No active uploads or downloads."
            color: Theme.palette.textMuted
            verticalAlignment: Text.AlignVCenter
        }

        ColumnLayout {
            visible: !!root.latestTransfer
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.spacing.tiny

            LogosText {
                text: root.latestTransfer
                    ? (root.latestTransfer.kind + " · " + root.latestTransfer.status) : ""
                color: Theme.palette.primary
                font.weight: Theme.typography.weightBold
            }
            LogosText {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: root.latestTransfer
                    ? (root.latestTransfer.filename || root.latestTransfer.cid || root.latestTransfer.transferId) : ""
                color: Theme.palette.text
            }
            LogosText {
                text: root.latestTransfer
                    ? (Utils.formatBytes(Number(root.latestTransfer.bytesDone || 0))
                       + " / " + Utils.formatBytes(Number(root.latestTransfer.bytesTotal || 0))) : ""
                color: Theme.palette.textSecondary
                font.family: Theme.typography.mono
            }
        }
    }
}

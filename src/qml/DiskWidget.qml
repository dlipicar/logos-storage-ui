import QtQuick
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import "Utils.js" as Utils

LogosFrame {
    id: root

    backgroundColor: Theme.palette.backgroundSecondary
    borderColor: "transparent"
    radius: Theme.spacing.radiusLarge

    implicitWidth: 500
    implicitHeight: 500

    property var backend: null
    property bool ready: false
    readonly property double total: ready && backend ? Number(backend.quotaMaxBytes || 0) : 0
    readonly property double used: ready && backend ? Number(backend.quotaUsedBytes || 0) : 0
    readonly property double reserved: ready && backend ? Number(backend.quotaReservedBytes || 0) : 0
    readonly property double totalBlocks: ready && backend ? Number(backend.totalBlocks || 0) : 0
    property double prevUsed: -1

    readonly property real fraction: root.total > 0 ? Math.min(root.used / root.total, 1.0) : 0

    onUsedChanged: {
        if (root.prevUsed >= 0 && root.used > root.prevUsed) {
            activityGraph.addActivity(root.used - root.prevUsed)
        }
        root.prevUsed = root.used
    }

    ColumnLayout {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: bottomTitle.top
        spacing: Theme.spacing.medium

        RowLayout {
            Layout.alignment: Qt.AlignTop

            ColumnLayout {
                Layout.alignment: Qt.AlignTop

                LogosText {
                    text: "Logos Storage"
                    font.pixelSize: Theme.typography.panelTitleText
                    color: Theme.palette.textMuted
                }

                VaultText {}
            }

            Item { Layout.fillWidth: true }

            ColumnLayout {
                Layout.alignment: Qt.AlignTop

                RowLayout {
                    Layout.alignment: Qt.AlignTop
                    spacing: Theme.spacing.small

                    LogosText {
                        text: Utils.formatBytes(root.used)
                        font.pixelSize: Theme.typography.panelTitleText
                        color: Theme.palette.text
                    }

                    LogosText {
                        text: " / " + Utils.formatBytes(root.total)
                        font.pixelSize: Theme.typography.panelTitleText
                        color: Theme.palette.textMuted
                    }

                    Image {
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        source: Qt.resolvedUrl("assets/hard-drive-2-line.svg")
                        sourceSize: Qt.size(64, 64)
                        fillMode: Image.PreserveAspectFit
                    }
                }

                LogosText {
                    text: root.totalBlocks + " blocks · " + Utils.formatBytes(root.reserved) + " reserved"
                    font.pixelSize: Theme.typography.secondaryText
                    color: Theme.palette.textSecondary
                    font.family: Theme.typography.mono
                }
            }
        }

        ArcGauge {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillWidth: true
            Layout.preferredHeight: 190
            fraction: root.fraction
        }

        DiskActivityGraph {
            id: activityGraph
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }

    BottomTitle {
        id: bottomTitle
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        title: "Storage Quota"
    }
}

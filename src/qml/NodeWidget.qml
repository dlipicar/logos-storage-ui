import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls

LogosFrame {
    id: root

    backgroundColor: Theme.palette.backgroundSecondary
    borderColor: "transparent"
    radius: Theme.spacing.radiusLarge

    implicitWidth: 320
    implicitHeight: 150

    property var backend: null
    property bool ready: false
    property string readiness: "offline"
    property bool blinkOn: false
    signal reportError(string title, string detail)

    readonly property string effectiveStatus: ready && backend ? (backend.nodeStatus || "stopped") : "stopped"

    readonly property color nodeStatusColor: {
        if (effectiveStatus === "starting" || effectiveStatus === "stopping")
            return Theme.palette.warning
        if (effectiveStatus === "running")
            return Theme.palette.success
        return Theme.palette.error
    }

    function toggleNode() {
        if (!root.ready || !root.backend || typeof logos === "undefined" || !logos)
            return
        if (root.effectiveStatus === "running") {
            logos.watch(root.backend.stopNode({}), function () {}, function (err) {
                root.reportError("Stop failed", err.detail || err.message || err.code || "")
            })
        } else {
            logos.watch(root.backend.startNode(), function () {}, function (err) {
                root.reportError("Start failed", err.detail || err.message || err.code || "")
            })
        }
    }

    DebugPopup {
        id: debugPopup
        backend: root.backend
        ready: root.ready
        onReportError: root.reportError
    }

    SettingsPopup {
        id: settingsPopup
        backend: root.backend
        ready: root.ready
        onReportError: root.reportError
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.spacing.small

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing.small

            Image {
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                source: Qt.resolvedUrl("assets/node-tree.svg")
                sourceSize: Qt.size(48, 48)
                fillMode: Image.PreserveAspectFit
            }

            LogosText {
                text: "Node"
                font.pixelSize: Theme.typography.panelTitleText
                color: Theme.palette.text
            }

            Rectangle {
                width: 10
                height: 10
                radius: 5
                color: root.nodeStatusColor
                opacity: (root.effectiveStatus === "starting" || root.effectiveStatus === "stopping")
                    ? (root.blinkOn ? 1.0 : 0.35) : 1.0
            }

            LogosText {
                text: root.effectiveStatus + " (" + root.readiness + ")"
                font.pixelSize: Theme.typography.secondaryText
                color: Theme.palette.textSecondary
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing.small

            LogosButton {
                objectName: "nodeStartStopButton"
                Layout.fillWidth: true
                text: root.effectiveStatus === "running" ? "Stop" : "Start"
                variant: root.effectiveStatus === "running"
                    ? LogosButton.Variant.Secondary : LogosButton.Variant.Primary
                enabled: root.ready && root.effectiveStatus !== "starting" && root.effectiveStatus !== "stopping"
                onClicked: root.toggleNode()
            }

            LogosButton {
                objectName: "nodeDebugButton"
                text: "Debug"
                variant: LogosButton.Variant.Secondary
                enabled: root.ready
                onClicked: debugPopup.open()
            }

            LogosButton {
                objectName: "nodeSettingsButton"
                text: "Controls"
                variant: LogosButton.Variant.Secondary
                enabled: root.ready
                onClicked: settingsPopup.open()
            }
        }
    }
}

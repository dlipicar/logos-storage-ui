import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import "Utils.js" as Utils

Popup {
    id: root
    objectName: "settingsPopup"
    popupType: Popup.Item
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(540, parent ? parent.width - 40 : 520)
    padding: Theme.spacing.large

    property var backend: null
    property bool ready: false
    signal reportError(string title, string detail)

    background: Rectangle {
        color: Theme.palette.backgroundSecondary
        border.color: Theme.palette.borderSubtle
        radius: Theme.spacing.radiusLarge
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.spacing.medium

        RowLayout {
            Layout.fillWidth: true
            LogosText {
                text: "Node Runtime Controls"
                font.pixelSize: Theme.typography.subtitleText
                font.weight: Theme.typography.weightBold
                Layout.fillWidth: true
            }
            LogosButton {
                text: "Close"
                compact: true
                onClicked: root.close()
            }
        }

        LogosText {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.palette.textSecondary
            font.pixelSize: Theme.typography.secondaryText
            text: "Node configuration is managed by Logos Core Runtime Control. Use these controls to adjust log verbosity or dial a peer directly."
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing.small

            LogosText { text: "Log level:" }
            LogosComboBox {
                id: logLevelBox
                Layout.fillWidth: true
                model: ["trace", "debug", "info", "notice", "warn", "error", "fatal"]
                currentIndex: Math.max(0, model.indexOf(root.backend ? (root.backend.logLevel || "info") : "info"))
            }
            LogosButton {
                text: "Apply"
                compact: true
                enabled: root.ready
                onClicked: {
                    if (!root.ready || !root.backend)
                        return
                    root.backend.setLogLevel({ level: logLevelBox.currentText }).then(
                        function () {},
                        function (err) { root.reportError("Log level failed", Utils.formatError(err)) }
                    )
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing.small

            LogosTextField {
                id: peerIdField
                Layout.fillWidth: true
                placeholderText: "Peer ID to connect"
            }
            LogosButton {
                text: "Connect"
                compact: true
                enabled: root.ready && peerIdField.text.trim() !== ""
                onClicked: {
                    if (!root.ready || !root.backend)
                        return
                    root.backend.connectPeer({ peerId: peerIdField.text.trim() }).then(
                        function () { peerIdField.text = "" },
                        function (err) { root.reportError("Connect peer failed", Utils.formatError(err)) }
                    )
                }
            }
        }
    }
}

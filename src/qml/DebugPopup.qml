import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import Logos.ViewKit
import "Utils.js" as Utils

Popup {
    id: root
    objectName: "debugPopup"
    popupType: Popup.Item
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(640, parent ? parent.width - 40 : 600)
    height: Math.min(460, parent ? parent.height - 40 : 420)
    padding: Theme.spacing.large

    property var backend: null
    property bool ready: false
    property string debugSummary: ""
    signal reportError(string title, string detail)

    onOpened: refreshDebug()

    function refreshDebug() {
        if (!root.ready || !root.backend)
            return
        root.backend.getDebugInfo().then(function (info) {
            if (!info)
                return
            const peers = info.routingPeers ? info.routingPeers.length : 0
            root.debugSummary =
                "Peer ID: " + (info.peerId || "") + "\n" +
                "SPR: " + (info.spr || "") + "\n" +
                "Addresses: " + (info.addrs ? info.addrs.join(", ") : "") + "\n" +
                "Routing table peers: " + peers + "\n" +
                "Data dir: " + (root.backend.dataDir || "") + "\n" +
                "Library version: " + (root.backend.libraryVersion || "") + "\n" +
                "Module version: " + (root.backend.moduleVersion || "")
        }, function (err) {
            root.reportError("Debug info failed", Utils.formatError(err))
        })
    }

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
                text: "Storage Node Diagnostics"
                font.pixelSize: Theme.typography.subtitleText
                font.weight: Theme.typography.weightBold
                Layout.fillWidth: true
            }
            LogosButton {
                text: "Refresh"
                compact: true
                variant: LogosButton.Variant.Secondary
                onClicked: root.refreshDebug()
            }
            LogosButton {
                text: "Close"
                compact: true
                onClicked: root.close()
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ViewTextArea {
                readOnly: true
                wrapMode: TextEdit.WrapAnywhere
                font.family: Theme.typography.mono
                color: Theme.palette.text
                text: root.debugSummary || (root.ready && root.backend
                    ? ("Peer ID: " + (root.backend.peerId || "") + "\nData dir: " + (root.backend.dataDir || ""))
                    : "Backend not ready")
            }
        }
    }
}

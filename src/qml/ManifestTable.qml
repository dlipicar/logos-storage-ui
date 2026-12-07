import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import "Utils.js" as Utils

LogosFrame {
    id: root
    objectName: "manifestTable"

    backgroundColor: Theme.palette.backgroundSecondary
    borderColor: "transparent"
    radius: Theme.spacing.radiusLarge

    property var backend: null
    property var manifestsModel: null
    property var transfersModel: null
    property bool running: false
    property int activeTab: 0  // 0: Datasets, 1: Transfers, 2: Names (SNS)
    signal reportError(string title, string detail)

    function toggleAdvertise(cid, nextVal) {
        if (!root.backend || typeof logos === "undefined" || !logos)
            return
        logos.watch(root.backend.setAdvertise({ cid: cid, advertise: nextVal }), function () {}, function (err) {
            root.reportError("Advertise toggle failed", err.detail || err.message || err.code || "")
        })
    }

    function removeDataset(cid) {
        if (!root.backend || typeof logos === "undefined" || !logos)
            return
        logos.watch(root.backend.remove({ cid: cid }), function () {}, function (err) {
            root.reportError("Remove failed", err.detail || err.message || err.code || "")
        })
    }

    function fetchDataset(cid) {
        if (!root.backend || typeof logos === "undefined" || !logos)
            return
        logos.watch(root.backend.fetch({ cid: cid }), function () {}, function (err) {
            root.reportError("Fetch failed", err.detail || err.message || err.code || "")
        })
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.spacing.medium

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing.small

            LogosButton {
                text: "Manifests (" + (root.manifestsModel ? root.manifestsModel.count : 0) + ")"
                variant: root.activeTab === 0 ? LogosButton.Variant.Primary : LogosButton.Variant.Secondary
                compact: true
                onClicked: root.activeTab = 0
            }
            LogosButton {
                text: "Transfers (" + (root.transfersModel ? root.transfersModel.count : 0) + ")"
                variant: root.activeTab === 1 ? LogosButton.Variant.Primary : LogosButton.Variant.Secondary
                compact: true
                onClicked: root.activeTab = 1
            }
            LogosButton {
                text: "Storage Names (SNS)"
                variant: root.activeTab === 2 ? LogosButton.Variant.Primary : LogosButton.Variant.Secondary
                compact: true
                onClicked: root.activeTab = 2
            }

            Item { Layout.fillWidth: true }

            LogosButton {
                text: "Refresh"
                variant: LogosButton.Variant.Secondary
                compact: true
                enabled: root.running
                onClicked: {
                    if (root.backend && typeof logos !== "undefined" && logos) {
                        logos.watch(root.backend.refreshStatus(), function () {}, function (err) {
                            root.reportError("Refresh failed", err.detail || err.message || err.code || "")
                        })
                    }
                }
            }
        }

        // Tab 0: Manifests (CborListModel)
        ListView {
            visible: root.activeTab === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: Theme.spacing.tiny
            model: root.manifestsModel

            delegate: Rectangle {
                width: ListView.view.width
                height: 48
                radius: Theme.spacing.radiusMedium
                color: Theme.palette.backgroundBlack

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.spacing.small
                    anchors.rightMargin: Theme.spacing.small
                    spacing: Theme.spacing.small

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        LogosText {
                            text: model.filename && model.filename !== "" ? model.filename : model.cid
                            color: Theme.palette.text
                            elide: Text.ElideMiddle
                            Layout.fillWidth: true
                        }
                        LogosText {
                            text: model.cid + " · " + Utils.formatBytes(Number(model.datasetSize || 0))
                            color: Theme.palette.textMuted
                            font.pixelSize: Theme.typography.secondaryText
                            font.family: Theme.typography.mono
                            elide: Text.ElideMiddle
                            Layout.fillWidth: true
                        }
                    }

                    LogosSwitch {
                        text: "Advertise"
                        checked: !!model.advertised
                        enabled: root.running
                        onToggled: root.toggleAdvertise(model.cid, checked)
                    }

                    LogosButton {
                        text: "Fetch"
                        compact: true
                        variant: LogosButton.Variant.Secondary
                        enabled: root.running
                        onClicked: root.fetchDataset(model.cid)
                    }

                    LogosButton {
                        text: "Remove"
                        compact: true
                        variant: LogosButton.Variant.Secondary
                        enabled: root.running
                        onClicked: root.removeDataset(model.cid)
                    }
                }
            }
        }

        // Tab 1: Transfers (CborListModel)
        ListView {
            visible: root.activeTab === 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: Theme.spacing.tiny
            model: root.transfersModel

            delegate: Rectangle {
                width: ListView.view.width
                height: 48
                radius: Theme.spacing.radiusMedium
                color: Theme.palette.backgroundBlack

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.spacing.small
                    anchors.rightMargin: Theme.spacing.small
                    spacing: Theme.spacing.small

                    LogosBadge {
                        text: model.kind + ":" + model.status
                    }
                    LogosText {
                        Layout.fillWidth: true
                        text: model.filename && model.filename !== "" ? model.filename : (model.cid || model.transferId)
                        color: Theme.palette.text
                        elide: Text.ElideMiddle
                    }
                    LogosText {
                        text: Utils.formatBytes(Number(model.bytesDone || 0))
                            + " / " + Utils.formatBytes(Number(model.bytesTotal || 0))
                        color: Theme.palette.textSecondary
                        font.family: Theme.typography.mono
                    }
                }
            }
        }

        // Tab 2: Storage Name Service (SNS)
        NamesList {
            visible: root.activeTab === 2
            Layout.fillWidth: true
            Layout.fillHeight: true
            backend: root.backend
            running: root.running
            onReportError: root.reportError
        }
    }
}

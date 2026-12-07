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
    property var activeFetches: []  // [{ cid, downloadId }]
    signal reportError(string title, string detail)

    function formatErr(err) {
        if (!err)
            return "unknown error"
        if (typeof err === "string")
            return err
        if (err.failure)
            return formatErr(err.failure)
        return err.detail || err.message || err.code || JSON.stringify(err)
    }

    function removeActiveFetch(downloadId) {
        const next = []
        for (let i = 0; i < root.activeFetches.length; ++i) {
            if (root.activeFetches[i].downloadId !== downloadId)
                next.push(root.activeFetches[i])
        }
        root.activeFetches = next
    }

    function toggleAdvertise(cid, nextVal) {
        if (!root.backend || typeof logos === "undefined" || !logos)
            return
        logos.watch(root.backend.setAdvertise({ cid: cid, advertise: nextVal }), function () {}, function (err) {
            root.reportError("Advertise toggle failed", root.formatErr(err))
        })
    }

    function removeDataset(cid) {
        if (!root.backend || typeof logos === "undefined" || !logos)
            return
        logos.watch(root.backend.remove({ cid: cid }), function () {}, function (err) {
            root.reportError("Remove failed", root.formatErr(err))
        })
    }

    function fetchDataset(cid) {
        if (!root.backend || typeof logos === "undefined" || !logos)
            return
        logos.watch(root.backend.fetch({ cid: cid }), function (res) {
            if (res && res.failure) {
                root.reportError("Fetch failed", root.formatErr(res.failure))
                return
            }
            const dlId = res && res.download_id !== undefined ? Number(res.download_id) : -1
            if (dlId >= 0) {
                const next = root.activeFetches.slice()
                next.push({ cid: cid, downloadId: dlId })
                root.activeFetches = next
                root.pollActiveFetches()
            }
        }, function (err) {
            root.reportError("Fetch failed", root.formatErr(err))
        })
    }

    function cancelFetch(transferId, cid) {
        if (!root.backend || typeof logos === "undefined" || !logos)
            return
        if (!transferId || transferId.indexOf("fetch-") !== 0)
            return
        const dlId = Number(transferId.substring(6))
        if (isNaN(dlId))
            return
        root.removeActiveFetch(dlId)
        logos.watch(root.backend.fetchCancel({ cid: cid, download_id: dlId }), function () {}, function (err) {
            root.reportError("Cancel failed", root.formatErr(err))
        })
    }

    function pollActiveFetches() {
        if (!root.backend || !root.running || typeof logos === "undefined" || !logos)
            return
        const snapshot = root.activeFetches.slice()
        for (let i = 0; i < snapshot.length; ++i) {
            const entry = snapshot[i]
            logos.watch(
                root.backend.fetchStatus({ cid: entry.cid, download_id: entry.downloadId }),
                function (st) {
                    if (!st || st.failure || st.done) {
                        root.removeActiveFetch(entry.downloadId)
                    }
                },
                function () {
                    root.removeActiveFetch(entry.downloadId)
                }
            )
        }
    }

    Timer {
        id: fetchPollTimer
        interval: 600
        repeat: true
        running: root.running && root.activeFetches.length > 0
        onTriggered: root.pollActiveFetches()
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
                    LogosButton {
                        visible: model.kind === "fetch" && model.status === "active"
                        text: "Cancel"
                        compact: true
                        variant: LogosButton.Variant.Secondary
                        enabled: root.running
                        onClicked: root.cancelFetch(model.transferId, model.cid)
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

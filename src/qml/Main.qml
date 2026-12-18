import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.View 1.0
import "Utils.js" as Utils

// Logos Storage UI (`qt-host.presentation.1`) — bound to sandboxed `storage_ui_backend` via `Logos.View 1.0`.
// Lifecycle and module configuration are owned by Runtime Control (Owner Row 63 / D6).
Item {
    id: root
    objectName: "storageUiRoot"
    implicitWidth: 960
    implicitHeight: 640
    Layout.fillWidth: true
    Layout.fillHeight: true

    readonly property var backend: Backend
    readonly property var manifestsModel: Backend.manifests
    readonly property var transfersModel: Backend.transfers
    readonly property bool ready: Backend.ready

    function requestStatusRefresh() {
        if (!Backend.ready)
            return
        Backend.refreshStatus().then(function () {}, function (err) {
            errorToast.show("Status refresh failed", Utils.formatError(err))
        })
    }

    Connections {
        target: Backend
        ignoreUnknownSignals: true

        function onReadyChanged() {
            if (Backend.ready)
                root.requestStatusRefresh()
        }

        function onStopped(err) {
            errorToast.show("Backend stopped", Utils.formatError(err) || "storage_ui_backend disconnected.")
        }

        function onError(payload) {
            const msg = payload && payload.message ? payload.message : String(payload || "")
            if (msg !== "")
                errorToast.show("Storage error", msg)
        }
    }

    Component.onCompleted: {
        if (Backend.ready)
            root.requestStatusRefresh()
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.palette.background
    }

    StorageView {
        anchors.fill: parent
        backend: root.backend
        manifestsModel: root.manifestsModel
        transfersModel: root.transfersModel
        ready: root.ready
        onReportError: function (title, detail) { errorToast.show(title, detail) }
    }

    ErrorToast {
        id: errorToast
        objectName: "errorToast"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.spacing.medium
    }
}

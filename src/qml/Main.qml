import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme

// Logos Storage UI v2 — bound to sandboxed `storage_ui_backend` via LogosQmlBridge v2.
// Lifecycle and module configuration are owned by Runtime Control (Owner Row 63 / D6).
Item {
    id: root
    objectName: "storageUiRoot"
    implicitWidth: 960
    implicitHeight: 640
    Layout.fillWidth: true
    Layout.fillHeight: true

    readonly property string moduleName: "storage_ui"
    readonly property var backend: typeof logos !== "undefined" && logos ? logos.module(moduleName) : null
    readonly property var manifestsModel: typeof logos !== "undefined" && logos
        ? logos.model(moduleName, "manifests", true) : null
    readonly property var transfersModel: typeof logos !== "undefined" && logos
        ? logos.model(moduleName, "transfers", true) : null
    property bool ready: backend !== null && typeof logos !== "undefined" && logos
        ? logos.isViewModuleReady(moduleName) : false

    Connections {
        target: typeof logos !== "undefined" && logos ? logos : null
        ignoreUnknownSignals: true

        function onViewModuleReadyChanged(mod, isReady) {
            if (mod !== root.moduleName)
                return
            root.ready = isReady && root.backend !== null
            if (root.ready) {
                logos.watch(root.backend.refreshStatus(), function () {}, function (err) {
                    errorToast.show("Status refresh failed", err.detail || err.message || err.code || "")
                })
            }
        }

        function onViewModuleCrashed(mod) {
            if (mod !== root.moduleName)
                return
            root.ready = false
            errorToast.show("Backend stopped", "storage_ui_backend disconnected.")
        }
    }

    Component.onCompleted: {
        if (root.ready && root.backend) {
            logos.watch(root.backend.refreshStatus(), function () {}, function (err) {
                errorToast.show("Status refresh failed", err.detail || err.message || err.code || "")
            })
        }
    }

    Connections {
        target: root.backend
        ignoreUnknownSignals: true

        function onError(payload) {
            const msg = payload && payload.message ? payload.message : String(payload || "")
            if (msg !== "")
                errorToast.show("Storage error", msg)
        }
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

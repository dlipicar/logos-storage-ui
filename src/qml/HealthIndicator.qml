import QtQuick

QtObject {
    id: root

    property var backend: null
    property bool ready: false
    property bool blinkOn: true
    readonly property int checkIntervalMs: 30000

    readonly property string readiness: ready && backend ? (backend.readiness || "offline") : "offline"

    property Timer blinkTimer: Timer {
        interval: 600
        repeat: true
        running: true
        onTriggered: root.blinkOn = !root.blinkOn
    }

    property Timer checkTimer: Timer {
        interval: root.checkIntervalMs
        repeat: true
        running: root.ready && root.backend !== null && root.backend.nodeStatus === "running"
        triggeredOnStart: false
        onTriggered: function () {
            if (root.backend && typeof logos !== "undefined" && logos) {
                logos.watch(root.backend.refreshStatus(), function () {}, function () {})
            }
        }
    }
}

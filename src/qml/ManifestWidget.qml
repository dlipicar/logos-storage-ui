import QtQuick
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls

LogosFrame {
    id: root

    backgroundColor: Theme.palette.backgroundSecondary
    borderColor: "transparent"
    radius: Theme.spacing.radiusLarge

    implicitWidth: 300
    implicitHeight: 120

    property var backend: null
    property bool running: false
    property bool isPrivate: false
    property bool busy: false
    signal reportError(string title, string detail)

    function submitFetch() {
        const input = cidInput.text.trim()
        if (!input || !root.backend || typeof logos === "undefined" || !logos)
            return
        root.busy = true
        logos.watch(
            root.backend.nameIsKey({ name_key: input }),
            function (res) {
                if (res && res.is_key) {
                    logos.watch(
                        root.backend.nameResolve({ name_key: input }),
                        function (resolved) {
                            if (resolved && resolved.found && resolved.cid) {
                                logos.watch(
                                    root.backend.downloadManifest({ cid: resolved.cid, private: root.isPrivate }),
                                    function () { root.busy = false },
                                    function (err) {
                                        root.busy = false
                                        root.reportError("Manifest fetch failed", err.detail || err.message || err.code || "")
                                    }
                                )
                            } else {
                                root.busy = false
                                root.reportError("Name not found", "No CID published for " + input)
                            }
                        },
                        function (err) {
                            root.busy = false
                            root.reportError("Name resolve failed", err.detail || err.message || err.code || "")
                        }
                    )
                } else {
                    logos.watch(
                        root.backend.downloadManifest({ cid: input, private: root.isPrivate }),
                        function () { root.busy = false },
                        function (err) {
                            root.busy = false
                            root.reportError("Manifest fetch failed", err.detail || err.message || err.code || "")
                        }
                    )
                }
            },
            function (err) {
                root.busy = false
                root.reportError("Lookup failed", err.detail || err.message || err.code || "")
            }
        )
        cidInput.text = ""
    }

    RowLayout {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: bottomTitle.top
        anchors.bottomMargin: Theme.spacing.small
        spacing: Theme.spacing.medium

        LogosTextField {
            id: cidInput
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            placeholderText: "CID or SNS name key"
            enabled: root.running && !root.busy
            background: CardFieldBackground {}
        }

        LogosButton {
            radius: Theme.spacing.radiusLarge
            text: root.busy ? "…" : "Fetch"
            implicitWidth: 96
            implicitHeight: 40
            variant: LogosButton.Variant.Secondary
            background: CardButtonBackground {}
            Layout.alignment: Qt.AlignTop
            enabled: cidInput.text.trim().length > 0 && root.running && !root.busy
            onClicked: root.submitFetch()
        }
    }

    BottomTitle {
        id: bottomTitle
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        title: "Fetch Manifest"
        color: Theme.palette.textSecondary
        hasSeparator: false
    }

    LogosSwitch {
        objectName: "fetchPrivateSwitch"
        anchors.right: parent.right
        y: bottomTitle.y + bottomTitle.labelCenterY - height / 2
        text: "Private"
        enabled: root.running
        checked: root.isPrivate
        onToggled: root.isPrivate = checked
    }
}

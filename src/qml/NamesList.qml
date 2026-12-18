import QtQuick
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import "Utils.js" as Utils

ColumnLayout {
    id: root
    objectName: "namesList"

    property var backend: null
    property bool running: false
    property string lastNameKey: ""
    property string lastResolvedCid: ""
    signal reportError(string title, string detail)

    spacing: Theme.spacing.medium

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing.small

        LogosTextField {
            id: labelField
            Layout.preferredWidth: 180
            placeholderText: "SNS label"
            enabled: root.running
        }
        LogosTextField {
            id: cidField
            Layout.fillWidth: true
            placeholderText: "Target CID"
            enabled: root.running
        }
        LogosButton {
            text: "Publish"
            variant: LogosButton.Variant.Primary
            compact: true
            enabled: root.running && labelField.text.trim() !== "" && cidField.text.trim() !== ""
            onClicked: {
                if (!root.backend)
                    return
                root.backend.namePublish({ label: labelField.text.trim(), cid: cidField.text.trim() }).then(
                    function (res) { root.lastNameKey = (res && res.nameKey) ? res.nameKey : "" },
                    function (err) { root.reportError("SNS publish failed", Utils.formatError(err)) }
                )
            }
        }
        LogosButton {
            text: "Unpublish"
            variant: LogosButton.Variant.Secondary
            compact: true
            enabled: root.running && labelField.text.trim() !== ""
            onClicked: {
                if (!root.backend)
                    return
                root.backend.nameStopPublishing({ label: labelField.text.trim() }).then(
                    function () { root.lastNameKey = "" },
                    function (err) { root.reportError("SNS unpublish failed", Utils.formatError(err)) }
                )
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing.small

        LogosTextField {
            id: keyField
            Layout.fillWidth: true
            placeholderText: "SNS name key to resolve or refresh"
            text: root.lastNameKey
            enabled: root.running
        }
        LogosButton {
            text: "Resolve"
            variant: LogosButton.Variant.Secondary
            compact: true
            enabled: root.running && keyField.text.trim() !== ""
            onClicked: {
                if (!root.backend)
                    return
                root.backend.nameResolve({ nameKey: keyField.text.trim() }).then(
                    function (res) {
                        root.lastResolvedCid = (res && res.found && res.cid) ? res.cid : "(not found)"
                    },
                    function (err) { root.reportError("SNS resolve failed", Utils.formatError(err)) }
                )
            }
        }
        LogosButton {
            text: "Refresh"
            variant: LogosButton.Variant.Secondary
            compact: true
            enabled: root.running && keyField.text.trim() !== ""
            onClicked: {
                if (!root.backend)
                    return
                root.backend.nameRefresh({ nameKey: keyField.text.trim() }).then(
                    function () {},
                    function (err) { root.reportError("SNS refresh failed", Utils.formatError(err)) }
                )
            }
        }
    }

    LogosText {
        visible: root.lastNameKey !== "" || root.lastResolvedCid !== ""
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.family: Theme.typography.mono
        color: Theme.palette.textSecondary
        text: (root.lastNameKey !== "" ? ("Published key: " + root.lastNameKey + "\n") : "")
            + (root.lastResolvedCid !== "" ? ("Resolved CID: " + root.lastResolvedCid) : "")
    }

    Item { Layout.fillHeight: true }
}

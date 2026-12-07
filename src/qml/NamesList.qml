import QtQuick
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls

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
                logos.watch(
                    root.backend.namePublish({ label: labelField.text.trim(), cid: cidField.text.trim() }),
                    function (res) { root.lastNameKey = (res && res.name_key) ? res.name_key : "" },
                    function (err) { root.reportError("SNS publish failed", err.detail || err.message || err.code || "") }
                )
            }
        }
        LogosButton {
            text: "Unpublish"
            variant: LogosButton.Variant.Secondary
            compact: true
            enabled: root.running && labelField.text.trim() !== ""
            onClicked: {
                logos.watch(
                    root.backend.nameStopPublishing({ label: labelField.text.trim() }),
                    function () { root.lastNameKey = "" },
                    function (err) { root.reportError("SNS unpublish failed", err.detail || err.message || err.code || "") }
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
                logos.watch(
                    root.backend.nameResolve({ name_key: keyField.text.trim() }),
                    function (res) {
                        root.lastResolvedCid = (res && res.found && res.cid) ? res.cid : "(not found)"
                    },
                    function (err) { root.reportError("SNS resolve failed", err.detail || err.message || err.code || "") }
                )
            }
        }
        LogosButton {
            text: "Refresh"
            variant: LogosButton.Variant.Secondary
            compact: true
            enabled: root.running && keyField.text.trim() !== ""
            onClicked: {
                logos.watch(
                    root.backend.nameRefresh({ name_key: keyField.text.trim() }),
                    function () {},
                    function (err) { root.reportError("SNS refresh failed", err.detail || err.message || err.code || "") }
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

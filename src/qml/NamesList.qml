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
    property var publishedNames: []
    signal reportError(string title, string detail)

    function refreshPublishedNames(reportErrors) {
        if (!root.backend || !root.running)
            return
        root.backend.nameList().then(
            function (res) {
                root.publishedNames = (res && res.names) ? res.names : []
            },
            function (err) {
                if (reportErrors)
                    root.reportError("SNS list failed", Utils.formatError(err))
            }
        )
    }

    onVisibleChanged: {
        if (visible && running)
            refreshPublishedNames(false)
    }

    onRunningChanged: {
        if (visible && running)
            refreshPublishedNames(false)
        else if (!running)
            publishedNames = []
    }

    spacing: Theme.spacing.medium

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing.small

        LogosTextField {
            id: labelField
            objectName: "nameLabelInput"
            Layout.preferredWidth: 180
            placeholderText: "SNS label"
            enabled: root.running
        }
        LogosTextField {
            id: cidField
            objectName: "nameCidInput"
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
                    function (res) {
                        root.lastNameKey = (res && res.nameKey) ? res.nameKey : ""
                        root.refreshPublishedNames(false)
                    },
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
                    function () {
                        root.lastNameKey = ""
                        root.refreshPublishedNames(false)
                    },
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
            objectName: "nameKeyInput"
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
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing.small

        LogosTextField {
            id: recordField
            objectName: "nameRecordInput"
            Layout.fillWidth: true
            placeholderText: "Signed base64url name record (for Refresh)"
            enabled: root.running
        }
        LogosButton {
            text: "Refresh"
            variant: LogosButton.Variant.Secondary
            compact: true
            enabled: root.running && keyField.text.trim() !== "" && recordField.text.trim() !== ""
            onClicked: {
                if (!root.backend)
                    return
                root.backend.nameRefresh({
                    nameKey: keyField.text.trim(),
                    record: recordField.text.trim()
                }).then(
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

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing.small

        LogosText {
            Layout.fillWidth: true
            text: "Published Names (" + root.publishedNames.length + ")"
            color: Theme.palette.textSecondary
        }
        LogosButton {
            text: "Reload"
            variant: LogosButton.Variant.Secondary
            compact: true
            enabled: root.running
            onClicked: root.refreshPublishedNames(true)
        }
    }

    ListView {
        id: publishedListView
        objectName: "publishedNamesListView"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: Theme.spacing.tiny
        model: root.publishedNames

        delegate: Rectangle {
            required property var modelData
            width: publishedListView.width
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
                        text: (modelData.label || "") + " -> " + (modelData.cid || "")
                        color: Theme.palette.text
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                    LogosText {
                        text: modelData.nameKey || ""
                        color: Theme.palette.textMuted
                        font.pixelSize: Theme.typography.secondaryText
                        font.family: Theme.typography.mono
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                }

                LogosButton {
                    text: "Select"
                    compact: true
                    variant: LogosButton.Variant.Secondary
                    enabled: root.running
                    onClicked: {
                        labelField.text = modelData.label || ""
                        cidField.text = modelData.cid || ""
                        keyField.text = modelData.nameKey || ""
                    }
                }
            }
        }
    }
}

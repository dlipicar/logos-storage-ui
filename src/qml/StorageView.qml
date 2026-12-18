import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import Logos.View 1.0
import "UploadPick.js" as UploadPick
import "Utils.js" as Utils

// qmllint disable unqualified
LogosStorageLayout {
    id: root

    property var backend: null
    property var manifestsModel: null
    property var transfersModel: null
    property bool ready: false

    signal reportError(string title, string detail)

    readonly property bool running: ready && backend && backend.nodeStatus === "running"
    readonly property int topBlockHeight: 465

    readonly property real topContentWidth: dashboardScroll.availableWidth
    readonly property string topMode: topContentWidth > 1250 ? "wide"
                                      : topContentWidth > 600 ? "medium" : "narrow"

    readonly property real diskBlockWidth:
        topMode === "wide" ? 0.4 * (topContentWidth - 2 * Theme.spacing.medium)
                           : topContentWidth
    readonly property real sideBlockWidth:
        topMode === "wide" ? 0.3 * (topContentWidth - 2 * Theme.spacing.medium)
        : topMode === "medium" ? (topContentWidth - Theme.spacing.medium) / 2
        : topContentWidth

    function startPowerboxUpload() {
        if (!root.ready || !root.backend)
            return
        Host.pickFile({ title: "Select file to upload to Logos Storage" }).then(
            function (file) {
                const picked = UploadPick.pickedFile(file)
                if (picked.error) {
                    if (file && typeof file.close === "function")
                        file.close()
                    root.reportError("Upload failed", picked.error)
                    return
                }
                uploadWidget.beginUpload(picked.size)
                const closePicked = function () {
                    if (file && typeof file.close === "function")
                        file.close()
                }
                root.backend.upload(file, { advertise: !!root.backend.advertise })
                    .progress(function (prog) {
                        if (prog)
                            uploadWidget.updateProgress(Number(prog.bytes || 0), Number(prog.total || 0))
                    })
                    .then(
                        function (result) {
                            closePicked()
                            const cid = result && result.cid ? result.cid : ""
                            uploadWidget.finishUpload(cid)
                        },
                        function (err) {
                            closePicked()
                            uploadWidget.reset()
                            root.reportError("Upload failed", Utils.formatError(err))
                        }
                    )
            },
            function (err) {
                const outcome = UploadPick.pickError(err)
                if (outcome.cancelled)
                    return
                root.reportError("Upload failed", outcome.error)
            }
        )
    }

    HealthIndicator {
        id: health
        backend: root.backend
        ready: root.ready
    }

    LogosScrollView {
        id: dashboardScroll
        anchors.fill: parent
        anchors.margins: Theme.spacing.medium
        contentWidth: availableWidth

        ColumnLayout {
            width: dashboardScroll.availableWidth
            spacing: Theme.spacing.medium

            GridLayout {
                id: topGrid
                Layout.fillWidth: true
                columnSpacing: Theme.spacing.medium
                rowSpacing: Theme.spacing.medium
                columns: root.topMode === "wide" ? 3 : root.topMode === "medium" ? 2 : 1

                DiskWidget {
                    id: diskWidget
                    Layout.fillWidth: true
                    Layout.preferredWidth: root.diskBlockWidth
                    Layout.columnSpan: root.topMode === "medium" ? 2 : 1
                    Layout.preferredHeight: root.topBlockHeight
                    backend: root.backend
                    ready: root.ready
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: root.sideBlockWidth
                    Layout.preferredHeight: root.topBlockHeight
                    spacing: Theme.spacing.medium

                    DownloadWidget {
                        id: downloadWidget
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        transfersModel: root.transfersModel
                    }

                    UploadWidget {
                        id: uploadWidget
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        running: root.running
                        onUploadRequested: root.startPowerboxUpload()
                    }

                    ManifestWidget {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        backend: root.backend
                        running: root.running
                        onReportError: root.reportError
                    }
                }

                ColumnLayout {
                    id: thirdCol
                    Layout.fillWidth: true
                    Layout.preferredWidth: root.sideBlockWidth
                    Layout.preferredHeight: root.topBlockHeight
                    spacing: Theme.spacing.medium

                    NodeWidget {
                        Layout.fillWidth: true
                        Layout.preferredHeight: (thirdCol.height - thirdCol.spacing) / 3
                        backend: root.backend
                        ready: root.ready
                        readiness: health.readiness
                        blinkOn: health.blinkOn
                        onReportError: root.reportError
                    }

                    PeersWidget {
                        Layout.fillWidth: true
                        Layout.preferredHeight: (thirdCol.height - thirdCol.spacing) * 2 / 3
                        backend: root.backend
                        running: root.running
                    }
                }
            }

            ManifestTable {
                id: manifestTable
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(
                    360, dashboardScroll.availableHeight - topGrid.height - Theme.spacing.medium)
                backend: root.backend
                manifestsModel: root.manifestsModel
                transfersModel: root.transfersModel
                running: root.running
                onReportError: root.reportError
            }
        }
    }
}

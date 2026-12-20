pragma ComponentBehavior: Bound
pragma Translator: "OfflineMapsPage"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: itemDetails
    objectName: "offlineMapDetailsDialog"

    required property MapDownloads downloads
    required property real hostWidth
    required property real hostHeight
    property string archiveName: ""
    readonly property var details: {
        downloads.activity
        downloads.regionTitle
        return downloads.itemDetails(archiveName)
    }

    signal downloadRequested(string archiveName)
    signal openMap(url file)
    signal openWeather(url file)
    signal linkError(string message)

    function showCatalogItem(catalogId: string) {
        archiveName = catalogId
        open()
    }

    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(hostWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    height: Math.min(implicitHeight, hostHeight - 2 * Kirigami.Units.largeSpacing)
    modal: true
    title: details.title || qsTr("Map details")
    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "offlineMapDetailsClose"
            text: qsTr("Close")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
        }
    }
    contentItem: QQC.ScrollView {
        objectName: "offlineMapDetailsScroll"
        clip: true
        contentWidth: availableWidth
        implicitHeight: detailsBody.implicitHeight
        ColumnLayout {
            id: detailsBody
            width: parent.width
            QQC.Label { text: itemDetails.details.type || ""; Layout.fillWidth: true; wrapMode: Text.Wrap }
            QQC.Label {
                objectName: "offlineMapDetailsDeprecated"
                visible: !!itemDetails.details.deprecated
                text: qsTr("This map is no longer supported.")
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "offlineMapDetailsSource"
                visible: !!itemDetails.details.sourceName
                text: visible ? qsTr("Source: %1").arg(itemDetails.details.sourceName) : ""
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "offlineMapDetailsDescription"
                text: itemDetails.details.description || ""
                visible: text.length > 0
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            QQC.Label {
                text: qsTr("Download size: %1").arg(itemDetails.details.downloadSize || qsTr("Unknown"))
                Layout.fillWidth: true
            }
            QQC.Label {
                text: qsTr("Installed size: %1").arg(itemDetails.details.installedSize || qsTr("Unknown"))
                Layout.fillWidth: true
            }
            QQC.Label {
                objectName: "offlineMapDetailsDate"
                readonly property var date: itemDetails.details.timestamp
                visible: date instanceof Date && !isNaN(date.getTime())
                text: visible ? qsTr("Map date: %1").arg(date.toLocaleDateString(Qt.locale(), Locale.ShortFormat)) : ""
                Layout.fillWidth: true
            }
            QQC.Label {
                text: itemDetails.details.installed ? qsTr("Installed") : qsTr("Not installed")
                Layout.fillWidth: true
            }
            Repeater {
                model: itemDetails.details.descriptionLinks || []
                delegate: QQC.Button {
                    required property var modelData
                    objectName: "offlineMapDescriptionLink"
                    Layout.fillWidth: true
                    text: modelData.label
                    onClicked: {
                        descriptionLink.catalogId = itemDetails.archiveName
                        descriptionLink.regionId = itemDetails.details.regionId
                        descriptionLink.destination = modelData.url
                        descriptionLink.open()
                    }
                }
            }
            QQC.Button {
                objectName: "offlineMapDetailsDownload"
                visible: !!itemDetails.details.archiveName && !itemDetails.details.deprecated
                          && !(itemDetails.details.installed && !itemDetails.details.updateAvailable
                               && !(itemDetails.details.fileName || "").toLowerCase().endsWith(".obf")
                               && !(itemDetails.details.fileName || "").toLowerCase().endsWith(".tifsqlite"))
                enabled: !itemDetails.downloads.activity.length
                text: {
                    if (itemDetails.details.installed && !itemDetails.details.updateAvailable)
                        return qsTr("Open")
                    return itemDetails.details.downloadActionLabel
                        || (itemDetails.details.updateAvailable ? qsTr("Update") : qsTr("Download"))
                }
                onClicked: {
                    if (itemDetails.details.installed && !itemDetails.details.updateAvailable) {
                        if ((itemDetails.details.fileName || "").toLowerCase().endsWith(".tifsqlite"))
                            itemDetails.openWeather(itemDetails.details.localUrl)
                        else
                            itemDetails.openMap(itemDetails.details.localUrl)
                        itemDetails.close()
                    } else {
                        itemDetails.downloadRequested(itemDetails.archiveName)
                        itemDetails.close()
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: descriptionLink
        objectName: "offlineMapDescriptionLinkConfirmation"
        property string catalogId
        property string regionId
        property string destination
        anchors.centerIn: QQC.Overlay.overlay
        width: itemDetails.width
        modal: true
        title: qsTr("Open external link?")
        onAccepted: {
            const details = itemDetails.downloads.itemDetails(catalogId)
            const links = details.descriptionLinks || []
            if (details.regionId !== regionId || !links.some(link => link.url === destination)) {
                itemDetails.close()
                itemDetails.linkError(qsTr("This link is no longer available."))
            } else if (!Qt.openUrlExternally(destination)) {
                itemDetails.close()
                itemDetails.linkError(qsTr("Could not open the link."))
            }
        }
        contentItem: QQC.Label {
            text: descriptionLink.destination
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "offlineMapDescriptionLinkCancel"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "offlineMapDescriptionLinkOpen"
                text: qsTr("Open link")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
    }
}

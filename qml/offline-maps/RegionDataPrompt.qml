pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: prompt
    required property MapDownloads downloads

    visible: !downloads.regionBoundariesAvailable
    spacing: Kirigami.Units.smallSpacing

    QQC.Label {
        objectName: "regionBoundariesUnavailable"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTr("Download data to browse maps by region.")
    }

    RowLayout {
        Layout.fillWidth: true

        QQC.Button {
            objectName: "downloadRegionBoundaries"
            enabled: !prompt.downloads.regionDownloadActive
            text: prompt.downloads.regionDownloadActive ? qsTr("Downloading region data…")
                : qsTr("Download region data")
            onClicked: prompt.downloads.downloadRegionBoundaries()
        }
        QQC.ToolButton {
            id: fileInfo
            objectName: "showRegionBoundariesPath"
            icon.name: "dialog-information"
            text: qsTr("Region data file")
            display: QQC.AbstractButton.IconOnly
            checkable: true
        }
    }

    QQC.Label {
        objectName: "regionBoundariesPath"
        Layout.fillWidth: true
        visible: fileInfo.checked
        text: prompt.downloads.regionBoundariesPath
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    QQC.Label {
        Layout.fillWidth: true
        visible: prompt.downloads.regionDownloadError.length > 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Region data download failed: %1").arg(prompt.downloads.regionDownloadError)
    }
}

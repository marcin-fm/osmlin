pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: panoramax ? "panoramaxSettingsDialog" : "mapillarySettingsDialog"
    property StreetImageryLayer layer
    property bool panoramax: false
    title: panoramax ? qsTr("Panoramax street imagery") : qsTr("Street-level imagery")
    anchors.centerIn: QQC.Overlay.overlay
    modal: true
    readonly property real maximumWidth: Kirigami.Units.gridUnit * 24
    property string selectedContributorId: ""
    property string selectedContributorLabel: ""
    width: Math.min((QQC.Overlay.overlay?.width ?? maximumWidth) - 2 * Kirigami.Units.largeSpacing,
                    maximumWidth)
    height: Math.min(implicitHeight, (QQC.Overlay.overlay?.height ?? implicitHeight)
                     - 2 * Kirigami.Units.largeSpacing)
    standardButtons: QQC.Dialog.Close

    function toDate(text) {
        const parts = /^(\d{4})-(\d{2})-(\d{2})$/.exec(text)
        if (!parts)
            return undefined
        const date = new Date(2000, 0, 1)
        date.setFullYear(Number(parts[1]), Number(parts[2]) - 1, Number(parts[3]))
        return Qt.formatDate(date, "yyyy-MM-dd") === text ? date : undefined
    }

    onOpened: {
        fromDate.text = layer ? Qt.formatDate(layer.from, "yyyy-MM-dd") : ""
        throughDate.text = layer ? Qt.formatDate(layer.through, "yyyy-MM-dd") : ""
        panorama.checked = layer?.panoramaOnly ?? false
        selectedContributorId = layer?.contributor ?? ""
        selectedContributorLabel = layer?.contributorLabel ?? ""
        contributor.text = selectedContributorLabel || selectedContributorId
        filterError.visible = false
    }
    onClosed: if (panoramax && layer) layer.cancelContributorLookup()

    contentItem: QQC.ScrollView {
      clip: true
      contentWidth: availableWidth
      ColumnLayout {
        width: parent.width
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            visible: !dialog.panoramax && !(dialog.layer?.available ?? false)
            wrapMode: Text.Wrap
            text: qsTr("A Mapillary access token is required. Set OSMLIN_MAPILLARY_ACCESS_TOKEN before starting osmlin.")
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: !!dialog.layer?.error
            text: dialog.layer?.error ?? ""
            wrapMode: Text.Wrap
        }
        QQC.Button {
            objectName: dialog.panoramax ? "retryPanoramax" : "retryMapillary"
            visible: !!dialog.layer?.error
            text: qsTr("Retry")
            onClicked: dialog.layer.retry()
        }
        QQC.Switch {
            objectName: dialog.panoramax ? "showPanoramaxInSettings" : "showMapillary"
            text: dialog.panoramax ? qsTr("Show Panoramax on the map") : qsTr("Show Mapillary on the map")
            enabled: dialog.layer?.available ?? false
            checked: dialog.layer?.showOnMap ?? false
            onToggled: {
                if (dialog.layer)
                    dialog.layer.showOnMap = checked
            }
        }
        QQC.Label { text: qsTr("From (YYYY-MM-DD)") }
        QQC.TextField {
            id: fromDate
            objectName: dialog.panoramax ? "panoramaxFrom" : "mapillaryFrom"
            Layout.fillWidth: true
            maximumLength: 10
            inputMethodHints: Qt.ImhDate
        }
        QQC.Label { text: qsTr("Through (YYYY-MM-DD)") }
        QQC.TextField {
            id: throughDate
            objectName: dialog.panoramax ? "panoramaxThrough" : "mapillaryThrough"
            Layout.fillWidth: true
            maximumLength: 10
            inputMethodHints: Qt.ImhDate
        }
        QQC.CheckBox {
            id: panorama
            objectName: dialog.panoramax ? "panoramaxPanoramasOnly" : "mapillaryPanoramasOnly"
            text: qsTr("Panoramas only")
        }
        QQC.Label {
            visible: dialog.panoramax
            text: qsTr("Contributor name or account ID")
        }
        QQC.TextField {
            id: contributor
            objectName: "panoramaxContributor"
            visible: dialog.panoramax
            Layout.fillWidth: true
            maximumLength: 128
            onTextEdited: {
                dialog.selectedContributorId = ""
                dialog.selectedContributorLabel = ""
                dialog.layer.cancelContributorLookup()
            }
        }
        QQC.Button {
            objectName: "lookupPanoramaxContributor"
            visible: dialog.panoramax
            enabled: !!dialog.layer && contributor.text.trim().length > 0 && !dialog.layer.contributorLookupLoading
            text: dialog.layer?.contributorLookupLoading ? qsTr("Searching…") : qsTr("Find contributor")
            onClicked: dialog.layer.lookupContributor(contributor.text)
        }
        QQC.Button {
            objectName: "selectPanoramaxContributor"
            visible: dialog.panoramax && !!dialog.layer?.contributorLookupId
            Layout.fillWidth: true
            text: dialog.layer?.contributorLookupLabel ?? ""
            onClicked: {
                dialog.selectedContributorId = dialog.layer.contributorLookupId
                dialog.selectedContributorLabel = dialog.layer.contributorLookupLabel
                contributor.text = dialog.selectedContributorLabel
                dialog.layer.cancelContributorLookup()
            }
        }
        QQC.Label {
            objectName: "panoramaxContributorLookupError"
            visible: dialog.panoramax && !!dialog.layer?.contributorLookupError
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: dialog.layer?.contributorLookupError ?? ""
        }
        QQC.Label {
            id: filterError
            objectName: dialog.panoramax ? "panoramaxFilterError" : "mapillaryFilterError"
            Layout.fillWidth: true
            visible: false
            wrapMode: Text.Wrap
            text: qsTr("Enter valid dates with the start on or before the end.")
        }
        QQC.Button {
            objectName: dialog.panoramax ? "applyPanoramaxFilters" : "applyMapillaryFilters"
            text: qsTr("Apply filters")
            enabled: dialog.layer !== null
            onClicked: {
                const from = dialog.toDate(fromDate.text)
                const through = dialog.toDate(throughDate.text)
                if ((!from && fromDate.text) || (!through && throughDate.text)
                        || !dialog.layer.setFilters(from ?? new Date(NaN), through ?? new Date(NaN), panorama.checked)) {
                    filterError.visible = true
                    return
                }
                if (dialog.panoramax && !dialog.layer.contributorLookupError && !dialog.layer.contributorLookupLoading)
                    dialog.layer.setContributorWithLabel(dialog.selectedContributorId || contributor.text,
                                                         dialog.selectedContributorLabel)
                dialog.close()
            }
        }
        QQC.Button {
            objectName: dialog.panoramax ? "clearPanoramaxFilters" : "clearMapillaryFilters"
            text: qsTr("Clear filters")
            enabled: dialog.layer !== null
            onClicked: {
                fromDate.text = ""
                throughDate.text = ""
                panorama.checked = false
                contributor.text = ""
                dialog.selectedContributorId = ""
                dialog.selectedContributorLabel = ""
                if (dialog.panoramax)
                    dialog.layer.cancelContributorLookup()
                filterError.visible = false
                dialog.layer.setFilters(new Date(NaN), new Date(NaN), false)
                if (dialog.panoramax)
                    dialog.layer.setContributor("")
            }
        }
        QQC.Button {
            objectName: dialog.panoramax ? "clearPanoramaxCache" : "clearMapillaryCache"
            text: qsTr("Clear tile cache")
            enabled: dialog.layer !== null
            onClicked: dialog.layer.clearCache()
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Tile cache: %1 / %2 KiB (memory only)")
                  .arg(Math.ceil((dialog.layer?.cacheBytes ?? 0) / 1024))
                  .arg(Math.ceil((dialog.layer?.cacheLimit ?? 0) / 1024))
        }
      }
    }
}

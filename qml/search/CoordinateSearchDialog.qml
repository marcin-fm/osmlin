pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "coordinateSearchDialog"

    required property ApplicationProfiles profiles
    required property MapSearch search
    property bool compactLayout: false
    property string formatId: ""
    property string initialLatitude: ""
    readonly property bool projected: formatId.startsWith("epsg:")
    property string message
    signal chosen(point location, int zoom)

    title: qsTr("Search coordinates")
    anchors.centerIn: QQC.Overlay.overlay
    width: {
        const available = QQC.Overlay.overlay?.width ?? 400
        const margin = compactLayout ? 4 * Kirigami.Units.gridUnit : 0
        return Math.min(Math.max(1, available - margin), Kirigami.Units.gridUnit * 26)
    }
    height: Math.min(implicitHeight, (QQC.Overlay.overlay?.height ?? 600)
                     - 2 * Kirigami.Units.largeSpacing)
    modal: true

    onOpened: {
        message = ""
        formatId = initialLatitude.length ? "builtin:ddd" : profiles.coordinateFormatIds[0]
        first.text = initialLatitude.length ? initialLatitude + ", " : ""
        first.cursorPosition = first.length
        initialLatitude = ""
        second.clear()
        first.forceActiveFocus()
    }

    ProjectedFormatsDialog {
        id: projectedFormats
        findFormats: query => dialog.profiles.searchProjectedFormats(query, [])
        onChosen: choice => dialog.formatId = choice
    }

    onFormatIdChanged: message = ""

    contentItem: QQC.ScrollView {
        objectName: "coordinateSearchScroll"
        clip: true
        contentWidth: availableWidth
        implicitHeight: fields.implicitHeight

        ColumnLayout {
        id: fields
        width: parent.width
        QQC.Label {
            Layout.fillWidth: true
            visible: formats.currentIndex < 0
            text: dialog.profiles.coordinateFormatTitle(dialog.formatId)
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            QQC.ComboBox {
                id: formats
                objectName: "coordinateSearchFormats"
                Layout.fillWidth: true
                Accessible.name: qsTr("Preferred coordinate formats")
                textRole: "title"
                valueRole: "id"
                model: {
                    const ids = Array.from(dialog.profiles.coordinateFormatIds)
                    if (!ids.includes(dialog.formatId) && dialog.formatId === "builtin:ddd")
                        ids.unshift(dialog.formatId)
                    return ids.map(id => ({id: id, title: dialog.profiles.coordinateFormatTitle(id)}))
                }
                currentIndex: model.findIndex(option => option.id === dialog.formatId)
                onActivated: dialog.formatId = currentValue
            }
            QQC.Button {
                objectName: "chooseProjectedSearchFormat"
                text: qsTr("EPSG…")
                onClicked: projectedFormats.open()
            }
        }

        QQC.TextField {
            id: first
            objectName: "coordinateSearchFirst"
            Layout.fillWidth: true
            placeholderText: dialog.projected ? qsTr("Easting") : qsTr("Coordinates")
            Accessible.name: placeholderText
            onTextChanged: dialog.message = ""
        }

        QQC.TextField {
            id: second
            objectName: "coordinateSearchNorthing"
            Layout.fillWidth: true
            visible: dialog.projected
            placeholderText: qsTr("Northing")
            Accessible.name: placeholderText
            onTextChanged: dialog.message = ""
        }

        QQC.Label {
            objectName: "coordinateSearchError"
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.message
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        }
    }

    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "cancelCoordinateSearch"
            text: qsTr("Cancel")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            onClicked: dialog.close()
        }
        QQC.Button {
            objectName: "showCoordinateSearch"
            text: qsTr("Show on map")
            enabled: first.text.trim().length > 0
                && (!dialog.projected || second.text.trim().length > 0)
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
            onClicked: {
                const text = dialog.projected
                    ? dialog.formatId + " " + first.text.trim() + "; " + second.text.trim()
                    : first.text
                const target = dialog.search.coordinateMapTarget(text)
                if (target.location === undefined) {
                    dialog.message = qsTr("Enter valid coordinates for this format.")
                } else {
                    dialog.close()
                    dialog.chosen(target.location, target.zoom)
                }
            }
        }
    }
}

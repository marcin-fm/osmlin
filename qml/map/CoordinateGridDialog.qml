pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: coordinateGrid
    required property MapView mapView
    required property real dialogWidth
    objectName: "coordinateGridDialog"
    title: qsTranslate("ConfigureMapPage", "Coordinates grid")
    modal: true
    anchors.centerIn: QQC.Overlay.overlay
    width: coordinateGrid.dialogWidth
    height: Math.min(implicitHeight, (QQC.Overlay.overlay?.height ?? implicitHeight)
                     - 2 * Kirigami.Units.largeSpacing)
    property color dayColor
    property color nightColor
    property string formatId
    property var pendingFormat: null
    onAboutToShow: {
        showGrid.checked = coordinateGrid.mapView.coordinateGridEnabled
        pendingFormat = null
        formatId = coordinateGrid.mapView.coordinateGridFormat
        minimumZoom.value = coordinateGrid.mapView.coordinateGridMinimum
        maximumZoom.value = coordinateGrid.mapView.coordinateGridMaximum
        labelPosition.currentIndex = coordinateGrid.mapView.coordinateGridCentered ? 1 : 0
        dayColor = coordinateGrid.mapView.coordinateGridDayColor
        nightColor = coordinateGrid.mapView.coordinateGridNightColor
    }
    footer: QQC.DialogButtonBox {
        standardButtons: QQC.DialogButtonBox.Cancel
        onRejected: coordinateGrid.reject()
        QQC.Button {
            objectName: "applyCoordinateGrid"
            text: qsTranslate("ConfigureMapPage", "Apply")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ApplyRole
            enabled: minimumZoom.contentItem.acceptableInput
                     && maximumZoom.contentItem.acceptableInput
                     && minimumZoom.contentItem.text.trim().length > 0
                     && maximumZoom.contentItem.text.trim().length > 0
                     && Number.fromLocaleString(minimumZoom.locale, minimumZoom.contentItem.text)
                        <= Number.fromLocaleString(maximumZoom.locale, maximumZoom.contentItem.text)
            onClicked: {
                if (coordinateGrid.mapView.setCoordinateGrid(showGrid.checked, coordinateGrid.formatId,
                                                              Number.fromLocaleString(minimumZoom.locale, minimumZoom.contentItem.text),
                                                              Number.fromLocaleString(maximumZoom.locale, maximumZoom.contentItem.text),
                                                              labelPosition.currentIndex === 1,
                                                              coordinateGrid.dayColor, coordinateGrid.nightColor))
                    coordinateGrid.accept()
            }
        }
    }
    contentItem: Item {
        implicitHeight: gridSettings.implicitHeight + 2 * Kirigami.Units.largeSpacing
        QQC.ScrollView {
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing
            objectName: "coordinateGridScroll"
            clip: true
            contentWidth: availableWidth
            Flickable {
                objectName: "coordinateGridFlick"
                contentWidth: width
                contentHeight: gridSettings.implicitHeight
                ColumnLayout {
                    id: gridSettings
                    width: parent.width
                    QQC.Switch {
                        id: showGrid
                        objectName: "showCoordinateGrid"
                        text: qsTranslate("ConfigureMapPage", "Show on map")
                    }
                    QQC.Label { text: qsTranslate("ConfigureMapPage", "Coordinate format") }
                    QQC.ComboBox {
                        id: gridFormat
                        objectName: "coordinateGridFormat"
                        delegate: QQC.ItemDelegate {
                            required property int index
                            required property var modelData
                            objectName: "coordinateGridFormat" + modelData.id
                            width: gridFormat.width
                            text: modelData[gridFormat.textRole]
                            highlighted: false
                        }
                        Layout.fillWidth: true
                        model: coordinateGrid.pendingFormat
                            ? coordinateGrid.mapView.coordinateGridFormats.concat([coordinateGrid.pendingFormat])
                            : coordinateGrid.mapView.coordinateGridFormats
                        currentIndex: model.findIndex(choice => choice.id === coordinateGrid.formatId)
                        textRole: "title"
                        valueRole: "id"
                        onActivated: coordinateGrid.formatId = currentValue
                        Accessible.name: qsTranslate("ConfigureMapPage", "Coordinate format")
                    }
                    QQC.Button {
                        objectName: "browseProjectedGridFormats"
                        Layout.fillWidth: true
                        text: qsTranslate("ConfigureMapPage", "Projected coordinate systems…")
                        onClicked: projectedGridFormats.open()
                    }
                    QQC.Label { text: qsTranslate("ConfigureMapPage", "Zoom levels") }
                    RowLayout {
                        QQC.SpinBox {
                            id: minimumZoom
                            objectName: "coordinateGridMinimum"
                            from: 0
                            to: 22
                            editable: true
                            Accessible.name: qsTranslate("ConfigureMapPage", "Minimum zoom level")
                        }
                        QQC.Label { text: "–" }
                        QQC.SpinBox {
                            id: maximumZoom
                            objectName: "coordinateGridMaximum"
                            from: 0
                            to: 22
                            editable: true
                            Accessible.name: qsTranslate("ConfigureMapPage", "Maximum zoom level")
                        }
                    }
                    QQC.Label { text: qsTranslate("ConfigureMapPage", "Label position") }
                    QQC.ComboBox {
                        id: labelPosition
                        objectName: "coordinateGridLabelPosition"
                        Layout.fillWidth: true
                        model: [qsTranslate("ConfigureMapPage", "Map edges"), qsTranslate("ConfigureMapPage", "Center of the map")]
                        Accessible.name: qsTranslate("ConfigureMapPage", "Label position")
                    }
                    RowLayout {
                        QQC.Button {
                            objectName: "coordinateGridDayColor"
                            text: qsTranslate("ConfigureMapPage", "Day color")
                            onClicked: {
                                gridColor.day = true
                                gridColor.selectedColor = coordinateGrid.dayColor
                                gridColor.open()
                            }
                        }
                        Rectangle {
                            Layout.preferredWidth: Kirigami.Units.gridUnit
                            Layout.preferredHeight: Kirigami.Units.gridUnit
                            color: coordinateGrid.dayColor
                        }
                        QQC.Button {
                            objectName: "coordinateGridNightColor"
                            text: qsTranslate("ConfigureMapPage", "Night color")
                            onClicked: {
                                gridColor.day = false
                                gridColor.selectedColor = coordinateGrid.nightColor
                                gridColor.open()
                            }
                        }
                        Rectangle {
                            Layout.preferredWidth: Kirigami.Units.gridUnit
                            Layout.preferredHeight: Kirigami.Units.gridUnit
                            color: coordinateGrid.nightColor
                        }
                    }
                }
            }
        }
    }
    ResponsiveColorDialog {
        id: gridColor
        property bool day
        title: day ? qsTranslate("ConfigureMapPage", "Day color") : qsTranslate("ConfigureMapPage", "Night color")
        onAccepted: {
            if (day)
                coordinateGrid.dayColor = selectedColor
            else
                coordinateGrid.nightColor = selectedColor
        }
    }
    ProjectedFormatsDialog {
        id: projectedGridFormats
        findFormats: query => coordinateGrid.mapView.searchProjectedGridFormats(query)
        onChosen: (formatId, title) => {
            if (!coordinateGrid.mapView.coordinateGridFormats.some(choice => choice.id === formatId))
                coordinateGrid.pendingFormat = { id: formatId, title: title }
            coordinateGrid.formatId = formatId
        }
    }
}

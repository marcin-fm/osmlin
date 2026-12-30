pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.Dialog {
    id: dialog
    objectName: "weatherForecastDialog"
    title: qsTr("Weather")
    standardButtons: Kirigami.Dialog.Close
    padding: Kirigami.Units.largeSpacing
    preferredWidth: Kirigami.Units.gridUnit * 22
    property bool compactLayout: false
    property WeatherForecast forecast
    property MapDownloads downloads
    property point mapCenter
    property var region: ({})
    onAboutToShow: region = downloads?.weatherRegionAt(mapCenter) ?? ({})
    onClosed: forecast?.stopPlayback()

    function useForecast(file) {
        return forecast.openForecast(file, forecast.ecmwfSelected)
    }

    FileDialog {
        id: filePicker
        title: qsTr("Open offline forecast")
        nameFilters: [qsTr("OsmAnd weather forecast (*.tifsqlite)")]
        onAccepted: dialog.useForecast(selectedFile)
    }

    QQC.Dialog {
        id: sourceSheet
        objectName: "weatherSourceSheet"
        parent: QQC.Overlay.overlay
        y: parent.height - height
        width: parent.width
        height: Math.min(implicitHeight, parent.height)
        margins: 0
        padding: 0
        modal: true
        focus: true
        title: qsTr("Data Source")
        onAboutToShow: sourceScroll.contentY = 0

        header: ColumnLayout {
            spacing: 4
            QQC.Label {
                Layout.fillWidth: true
                Layout.topMargin: 16
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                text: sourceSheet.title
                font.bold: true
                font.pixelSize: 16
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
            QQC.Label {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                text: qsTr("OsmAnd provides weather data from two sources:")
                opacity: 0.78
                wrapMode: Text.Wrap
            }
        }

        contentItem: Flickable {
            id: sourceScroll
            implicitHeight: choices.implicitHeight
            contentWidth: width
            contentHeight: choices.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            QQC.ScrollBar.vertical: QQC.ScrollBar {}

            ColumnLayout {
                id: choices
                width: sourceScroll.width
                spacing: 0

                Repeater {
                    model: [
                        { name: "GFS", description: qsTr("Global Forecast System from National Centers for Environmental Prediction"), ecmwf: false },
                        { name: "ECMWF", description: qsTr("European Centre for Medium-Range Weather Forecasts"), ecmwf: true }
                    ]
                    delegate: QQC.RadioDelegate {
                        id: sourceRow
                        required property var modelData
                        objectName: "selectWeatherSource-" + modelData.name
                        activeFocusOnTab: true
                        Layout.fillWidth: true
                        Layout.minimumHeight: 64
                        leftPadding: 16
                        rightPadding: 16
                        topPadding: 8
                        bottomPadding: 8
                        spacing: 16
                        text: modelData.name
                        checked: !!dialog.forecast && dialog.forecast.ecmwfSelected === modelData.ecmwf
                        enabled: !!dialog.forecast && !dialog.forecast.busy
                        Accessible.description: modelData.description
                        property bool verticalTouchSwipe: false
                        PointHandler {
                            acceptedDevices: PointerDevice.TouchScreen
                            property point origin
                            onActiveChanged: {
                                if (active) {
                                    origin = point.scenePosition
                                    sourceRow.verticalTouchSwipe = false
                                } else {
                                    Qt.callLater(() => sourceRow.verticalTouchSwipe = false)
                                }
                            }
                            onPointChanged: {
                                if (active && Math.abs(point.scenePosition.y - origin.y) > Kirigami.Units.gridUnit
                                        && Math.abs(point.scenePosition.y - origin.y) > Math.abs(point.scenePosition.x - origin.x))
                                    sourceRow.verticalTouchSwipe = true
                            }
                        }
                        onActiveFocusChanged: {
                            if (activeFocus) {
                                const top = sourceRow.mapToItem(choices, 0, 0).y
                                sourceScroll.contentY = Math.max(0, Math.min(
                                    sourceScroll.contentHeight - sourceScroll.height,
                                    Math.max(top + sourceRow.height - sourceScroll.height,
                                             Math.min(sourceScroll.contentY, top))))
                            }
                        }
                        background: Rectangle {
                            color: sourceRow.visualFocus ? Qt.alpha(sourceRow.palette.highlight, 0.18) : "transparent"
                            border.color: sourceRow.visualFocus ? sourceRow.palette.highlight : "transparent"
                            border.width: sourceRow.visualFocus ? 1 : 0
                        }
                        indicator: Rectangle {
                            x: sourceRow.mirrored ? sourceRow.width - width - sourceRow.rightPadding
                                                  : sourceRow.leftPadding
                            y: (sourceRow.height - height) / 2
                            width: 20
                            height: width
                            radius: width / 2
                            border.width: 2
                            border.color: sourceRow.checked ? sourceRow.palette.highlight
                                                           : sourceRow.palette.buttonText
                            color: "transparent"
                            Rectangle {
                                anchors.centerIn: parent
                                width: 10
                                height: width
                                radius: width / 2
                                color: sourceRow.palette.highlight
                                visible: sourceRow.checked
                            }
                        }
                        contentItem: ColumnLayout {
                            spacing: 2
                            LayoutMirroring.enabled: sourceRow.mirrored
                            QQC.Label {
                                Layout.fillWidth: true
                                Layout.leftMargin: sourceRow.indicator.width + sourceRow.spacing
                                text: sourceRow.text
                                font.pixelSize: 16
                            }
                            QQC.Label {
                                Layout.fillWidth: true
                                Layout.leftMargin: sourceRow.indicator.width + sourceRow.spacing
                                text: sourceRow.modelData.description
                                opacity: 0.78
                                wrapMode: Text.Wrap
                            }
                        }
                        onClicked: {
                            if (verticalTouchSwipe) {
                                checked = Qt.binding(() => !!dialog.forecast
                                                     && dialog.forecast.ecmwfSelected === modelData.ecmwf)
                                return
                            }
                            dialog.forecast.ecmwfSelected = modelData.ecmwf
                            sourceSheet.close()
                        }
                    }
                }
            }
        }

        footer: QQC.Pane {
            padding: 16
            contentItem: QQC.Button {
                objectName: "cancelWeatherSource"
                text: qsTr("Cancel")
                onClicked: sourceSheet.close()
            }
        }
    }

    QQC.Dialog {
        id: removeConfirmation
        objectName: "confirmRemoveWeatherForecast"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Remove forecast?")
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        property string regionId: ""
        property string forecastTitle: ""
        onAccepted: {
            if (dialog.forecast && !dialog.forecast.busy
                    && dialog.forecast.downloadedRegion === regionId
                    && dialog.forecast.title === forecastTitle)
                dialog.forecast.clear()
        }
        QQC.Label {
            text: qsTr("Remove forecast %1?").arg(removeConfirmation.forecastTitle)
            wrapMode: Text.Wrap
        }
    }

    ColumnLayout {
        objectName: "weatherDialogContent"
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            text: dialog.forecast?.title || qsTr("Download a forecast around the map center or open an offline forecast.")
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            enabled: !dialog.forecast?.busy

            QQC.ComboBox {
                id: modelPicker
                objectName: "weatherModel"
                visible: !dialog.compactLayout
                Accessible.name: qsTr("Forecast model")
                model: ["GFS", "ECMWF"]
                currentIndex: dialog.forecast?.ecmwfSelected ? 1 : 0
                onActivated: dialog.forecast.ecmwfSelected = currentIndex === 1
            }

            QQC.Button {
                objectName: "openWeatherSource"
                visible: dialog.compactLayout
                enabled: !!dialog.forecast
                icon.name: "configure"
                text: dialog.forecast?.ecmwfSelected ? "ECMWF" : "GFS"
                Accessible.name: qsTr("Data Source") + ": " + text
                onClicked: sourceSheet.open()
            }

            QQC.Button {
                Layout.fillWidth: true
                text: qsTr("Open forecast…")
                onClicked: filePicker.open()
            }
        }

        QQC.Button {
            objectName: "downloadWeatherForecast"
            Layout.fillWidth: true
            text: qsTr("Download at map center")
            enabled: !!dialog.forecast && !dialog.forecast.busy
            onClicked: dialog.forecast.downloadAt(dialog.mapCenter, dialog.forecast.ecmwfSelected)
        }

        QQC.Button {
            objectName: "downloadRegionalWeatherForecast"
            Layout.fillWidth: true
            visible: (dialog.region.bounds?.length ?? 0) > 0
            enabled: !!dialog.forecast && !dialog.forecast.busy
            text: qsTr("Download for %1").arg(dialog.region.title ?? "")
            onClicked: dialog.forecast.downloadRegion(dialog.region.id, dialog.region.bounds,
                                                       dialog.forecast.ecmwfSelected, dialog.region.title)
        }

        QQC.ComboBox {
            id: installedRegionPicker
            objectName: "installedWeatherRegions"
            Layout.fillWidth: true
            visible: count > 0
            enabled: !dialog.forecast?.busy
            Accessible.name: qsTr("Downloaded weather regions")
            model: dialog.forecast?.installedRegions ?? []
            textRole: "title"
            valueRole: "id"
            currentValue: dialog.forecast?.downloadedRegion ?? ""
            displayText: currentIndex < 0 ? qsTr("Open downloaded region…") : currentText
            onActivated: dialog.forecast.openRegion(currentValue)
        }

        QQC.Label {
            objectName: "weatherRegionMetadata"
            Layout.fillWidth: true
            visible: installedRegionPicker.currentIndex >= 0
                     && installedRegionPicker.currentValue === dialog.forecast?.downloadedRegion
            property var metadata: visible ? installedRegionPicker.model[installedRegionPicker.currentIndex] : null
            text: metadata ? (metadata.lastRefresh && !isNaN(metadata.lastRefresh.getTime())
                    ? qsTr("Last updated: %1 · Size: %2")
                        .arg(metadata.lastRefresh.toLocaleString(Qt.locale(), Locale.ShortFormat))
                        .arg((metadata.size / (1024 * 1024)).toLocaleString(Qt.locale(), 'f', 1) + " MB")
                    : qsTr("Size: %1").arg((metadata.size / (1024 * 1024)).toLocaleString(Qt.locale(), 'f', 1) + " MB")) : ""
            wrapMode: Text.Wrap
        }

        QQC.Label {
            Layout.fillWidth: true
            visible: !!dialog.forecast?.downloadedRegion
            text: qsTr("Update the downloaded region")
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !!dialog.forecast?.downloadedRegion
            QQC.ComboBox {
                objectName: "weatherUpdateInterval"
                Accessible.name: qsTr("Regional forecast update interval")
                model: [qsTr("Manually"), qsTr("Twice a day"), qsTr("Daily"), qsTr("Weekly")]
                currentIndex: dialog.forecast?.updateInterval ?? 0
                onActivated: dialog.forecast.updateInterval = currentIndex
            }
        }

        QQC.CheckBox {
            objectName: "weatherWifiOnly"
            visible: !!dialog.forecast?.downloadedRegion
            text: qsTr("Wi-Fi only")
            checked: dialog.forecast?.wifiOnly ?? false
            onToggled: dialog.forecast.wifiOnly = checked
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dialog.forecast?.busy ?? false

            QQC.BusyIndicator {
                running: parent.visible
            }
            QQC.Label {
                Layout.fillWidth: true
                text: dialog.forecast?.downloading ? qsTr("Downloading forecast…") : qsTr("Opening forecast…")
                wrapMode: Text.Wrap
            }
            QQC.Button {
                objectName: "cancelWeatherDownload"
                visible: dialog.forecast?.downloading ?? false
                text: qsTr("Cancel")
                onClicked: dialog.forecast.cancelDownload()
            }
        }

        Kirigami.InlineMessage {
            objectName: "weatherForecastError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            visible: text.length > 0
            text: dialog.forecast?.error ?? ""
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        QQC.Label {
            objectName: "weatherDownloadSummary"
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.forecast?.downloadSummary ?? ""
            wrapMode: Text.Wrap
        }

        Kirigami.InlineMessage {
            objectName: "staleWeatherForecast"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Warning
            visible: dialog.forecast?.stale ?? false
            text: qsTr("This forecast has expired. Update or download a new forecast for current weather.")
        }

        QQC.ComboBox {
            Layout.fillWidth: true
            objectName: "weatherBand"
            Accessible.name: qsTr("Weather layer")
            model: [qsTr("Off"), qsTr("Clouds"), qsTr("Temperature"), qsTr("Pressure"),
                    qsTr("Wind speed"), qsTr("Precipitation")]
            enabled: !!dialog.forecast?.title
            currentIndex: dialog.forecast?.band ?? WeatherForecast.Off
            onActivated: dialog.forecast.band = currentIndex
        }

        QQC.Label {
            Layout.fillWidth: true
            text: qsTr("Measurement unit")
            visible: dialog.forecast && dialog.forecast.band !== WeatherForecast.Off
        }

        QQC.ComboBox {
            id: unitPicker
            objectName: "weatherUnit"
            Layout.fillWidth: true
            visible: dialog.forecast && dialog.forecast.band !== WeatherForecast.Off
            Accessible.name: qsTr("Weather measurement unit")
            property var units: {
                if (!dialog.forecast)
                    return []
                // selectionChanged invalidates the band property and refreshes the choices.
                const band = dialog.forecast.band
                return ["auto"].concat(dialog.forecast.availableUnits(band))
            }
            model: units.map(unit => unit === "auto" ? qsTr("Automatic") : unit)
            currentIndex: {
                if (!dialog.forecast)
                    return 0
                const band = dialog.forecast.band
                return Math.max(0, units.indexOf(dialog.forecast.unitChoice(band)))
            }
            onActivated: dialog.forecast.setUnitChoice(dialog.forecast.band, units[currentIndex])
        }

        QQC.Slider {
            objectName: "weatherOpacity"
            Layout.fillWidth: true
            visible: dialog.forecast && dialog.forecast.band !== WeatherForecast.Off
            Accessible.name: qsTr("Weather layer opacity")
            from: 0
            to: 1
            stepSize: 0.01
            value: dialog.forecast?.opacity ?? 0
            onMoved: dialog.forecast.opacity = value
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !!dialog.forecast?.title

            QQC.Button {
                objectName: "toggleWeatherPlayback"
                Accessible.name: dialog.forecast?.playing ? qsTr("Pause forecast playback") : qsTr("Play forecast playback")
                text: dialog.forecast?.playing ? qsTr("Pause") : qsTr("Play")
                enabled: !!dialog.forecast && (dialog.forecast.playing
                         || (dialog.forecast.canPlay && !dialog.forecast.busy))
                onClicked: dialog.forecast.togglePlayback()
            }
            QQC.Button {
                objectName: "previousForecastTime"
                Accessible.name: qsTr("Earlier forecast")
                icon.name: "go-previous"
                enabled: timePicker.currentIndex > 0
                onClicked: dialog.forecast.selectedTime--
            }
            QQC.ComboBox {
                id: timePicker
                objectName: "weatherTime"
                Layout.fillWidth: true
                Accessible.name: qsTr("Forecast time")
                model: (dialog.forecast?.times ?? []).map(time => time.toLocaleString(Qt.locale(), Locale.ShortFormat))
                currentIndex: dialog.forecast?.selectedTime ?? -1
                onActivated: dialog.forecast.selectedTime = currentIndex
            }
            QQC.Button {
                objectName: "nextForecastTime"
                Accessible.name: qsTr("Later forecast")
                icon.name: "go-next"
                enabled: timePicker.currentIndex + 1 < timePicker.count
                onClicked: dialog.forecast.selectedTime++
            }
        }

        QQC.Button {
            objectName: "removeWeatherForecast"
            text: qsTr("Remove forecast")
            visible: !!dialog.forecast?.title
            enabled: !dialog.forecast?.busy
            onClicked: {
                removeConfirmation.regionId = dialog.forecast.downloadedRegion
                removeConfirmation.forecastTitle = dialog.forecast.title
                removeConfirmation.open()
            }
        }

        QQC.Label {
            text: qsTr("Contour lines")
            visible: !!dialog.forecast?.title
        }

        QQC.ComboBox {
            id: contourPicker
            objectName: "weatherContourBand"
            Accessible.name: qsTr("Weather contour lines")
            Layout.fillWidth: true
            visible: !!dialog.forecast?.title
            textRole: "label"
            valueRole: "band"
            model: {
                if (!dialog.forecast)
                    return []
                const ecmwf = dialog.forecast.ecmwfSelected
                const title = dialog.forecast.title
                return [
                    { label: qsTr("None"), band: WeatherForecast.Off, icon: "" },
                    { label: qsTr("Temperature"), band: WeatherForecast.Temperature, icon: "contour-temperature.svg" },
                    { label: qsTr("Precipitation"), band: WeatherForecast.Precipitation, icon: "contour-precipitation.svg" },
                    { label: qsTr("Wind"), band: WeatherForecast.Wind, icon: "contour-wind.svg" },
                    { label: qsTr("Cloud"), band: WeatherForecast.Clouds, icon: "contour-clouds.svg" },
                    { label: qsTr("Air pressure"), band: WeatherForecast.Pressure, icon: "contour-pressure.svg" }
                ].filter(item => dialog.forecast.supportsContourBand(item.band))
            }
            currentValue: dialog.forecast?.contourBand ?? WeatherForecast.Off
            onActivated: dialog.forecast.contourBand = currentValue

            delegate: QQC.RadioDelegate {
                id: contourRow
                required property int index
                required property var modelData
                objectName: "weatherContourOption-" + modelData.band
                width: contourPicker.popup.availableWidth
                implicitHeight: Math.max(Kirigami.Units.gridUnit * 2.5,
                                         implicitContentHeight + topPadding + bottomPadding)
                spacing: Kirigami.Units.largeSpacing
                text: modelData.label
                checked: contourPicker.currentIndex === index
                highlighted: contourPicker.highlightedIndex === index
                Rectangle {
                    parent: contourRow.indicator
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.color: contourRow.highlighted ? contourRow.palette.highlightedText
                                                        : contourRow.palette.buttonText
                    visible: !contourRow.checked
                    Accessible.ignored: true
                }
                contentItem: RowLayout {
                    spacing: contourRow.spacing
                    LayoutMirroring.enabled: contourRow.mirrored
                    Kirigami.Icon {
                        Layout.preferredWidth: Kirigami.Units.gridUnit
                        Layout.preferredHeight: Layout.preferredWidth
                        source: contourRow.modelData.icon.length > 0
                            ? Qt.resolvedUrl(contourRow.modelData.icon) : "edit-clear"
                        isMask: true
                        color: contourRow.highlighted ? contourRow.palette.highlightedText
                                                      : contourRow.palette.buttonText
                        Accessible.ignored: true
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        text: contourRow.text
                        elide: Text.ElideRight
                        color: contourRow.highlighted ? contourRow.palette.highlightedText
                                                      : contourRow.palette.buttonText
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: !!dialog.forecast?.title && dialog.forecast.contourBand !== WeatherForecast.Off
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.fillWidth: true
                QQC.Label {
                    Layout.fillWidth: true
                    text: qsTr("Transparency")
                }
                QQC.Label {
                    text: qsTr("%1%").arg(transparency.value)
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                }
            }
            QQC.Slider {
                id: transparency
                objectName: "weatherContourTransparency"
                Layout.fillWidth: true
                Accessible.name: qsTr("Contour transparency")
                from: 0
                to: 100
                stepSize: 1
                snapMode: QQC.Slider.SnapAlways
                value: Math.round(100 * (1 - (dialog.forecast?.contourOpacity ?? 0.5)))
                onMoved: dialog.forecast.contourOpacity = 1 - value / 100
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.Label {
                    Layout.fillWidth: true
                    text: qsTr("0")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                }
                QQC.Label {
                    text: qsTr("100")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                }
            }
        }
    }
}

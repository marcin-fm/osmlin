pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: workflow
    objectName: "weatherWorkflow"

    required property bool weatherActive
    required property bool compactLayout
    required property var drawer
    required property var drawerIconSource
    required property WeatherForecast forecast
    required property MapDownloads downloads
    required property point mapCenter

    readonly property alias action: weatherAction
    signal offlineNavigationWeatherOpened()

    function openOfflineForecast(file) {
        if (!forecast)
            return
        forecast.openForecast(file, forecast.ecmwfSelected)
        offlineNavigationWeatherOpened()
        weatherDialog.open()
    }

    Kirigami.Action {
        id: weatherAction
        objectName: "weatherAction"
        text: qsTr("Weather")
        icon.name: workflow.drawer.isMenu ? "weather-few-clouds" : ""
        icon.source: workflow.drawerIconSource("weather")
        visible: workflow.weatherActive
        onTriggered: weatherDialog.open()
    }

    WeatherForecastDialog {
        id: weatherDialog
        objectName: "weatherForecastDialog"
        parent: QQC.Overlay.overlay
        compactLayout: workflow.compactLayout
        forecast: workflow.forecast
        mapCenter: workflow.mapCenter
        downloads: workflow.downloads
    }
}

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "routePlacesPage"
    title: qsTr("Show along the route")
    required property RoutePlaces routePlaces
    signal placeChosen(point location, string title, string group, bool favorite)
    signal closeRequested()

    actions: Kirigami.Action {
        text: qsTr("Back to route options")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    component RadiusPicker: QQC.ComboBox {
        id: radius
        required property int metres
        Accessible.name: qsTr("Search radius")
        model: [50, 100, 200, 500, 1000, 2000, 5000]
        currentIndex: model.indexOf(metres)
        displayText: units(currentValue)
        delegate: QQC.ItemDelegate {
            required property int modelData
            width: ListView.view.width
            text: radius.units(modelData)
        }
        function units(metres) {
            return metres >= 1000 ? qsTr("%1 km").arg(metres / 1000)
                                  : qsTr("%1 m").arg(metres)
        }
    }

    ListView {
        id: results
        model: page.routePlaces.places
        header: ColumnLayout {
            width: results.width
            spacing: Kirigami.Units.smallSpacing

            QQC.SwitchDelegate {
                objectName: "showWaypointsAlongRoute"
                Layout.fillWidth: true
                text: qsTr("Track waypoints")
                checked: page.routePlaces.showWaypoints
                onToggled: page.routePlaces.showWaypoints = checked
            }

            QQC.SwitchDelegate {
                objectName: "showFavoritesAlongRoute"
                Layout.fillWidth: true
                text: qsTr("Favorites")
                checked: page.routePlaces.showFavorites
                onToggled: page.routePlaces.showFavorites = checked
            }

            RowLayout {
                Layout.fillWidth: true
                enabled: page.routePlaces.showFavorites
                QQC.Label {
                    Layout.fillWidth: true
                    text: qsTr("Search radius")
                }
                RadiusPicker {
                    objectName: "routeFavoritesRadius"
                    metres: page.routePlaces.radius
                    onActivated: page.routePlaces.radius = currentValue
                }
            }

            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Points of interest")
            }

            QQC.ComboBox {
                objectName: "routePoiFilter"
                Accessible.name: qsTr("Points of interest")
                Layout.fillWidth: true
                model: page.routePlaces.poiFilters
                textRole: "title"
                valueRole: "key"
                currentValue: page.routePlaces.poiFilter
                onActivated: page.routePlaces.poiFilter = currentValue
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "routePoiFilter-" + modelData.key
                    width: ListView.view.width
                    text: modelData.title
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: page.routePlaces.poiFilter !== ""
                QQC.Label {
                    Layout.fillWidth: true
                    text: qsTr("POI search radius")
                }
                RadiusPicker {
                    objectName: "routePoiRadius"
                    metres: page.routePlaces.poiRadius
                    onActivated: page.routePlaces.poiRadius = currentValue
                }
            }

            QQC.BusyIndicator {
                Layout.alignment: Qt.AlignHCenter
                visible: running
                running: page.routePlaces.poiBusy
                Accessible.name: qsTr("Searching for points of interest")
            }

            QQC.SwitchDelegate {
                objectName: "showAlarmsAlongRoute"
                Layout.fillWidth: true
                text: qsTr("Traffic warnings")
                checked: page.routePlaces.showAlarms
                onToggled: page.routePlaces.showAlarms = checked
            }

            Repeater {
                model: [
                    { name: "traffic", label: qsTr("Show traffic warnings"), flag: RoutePlaces.Traffic },
                    { name: "cameras", label: qsTr("Show cameras"), flag: RoutePlaces.Cameras },
                    { name: "pedestrians", label: qsTr("Show pedestrian warnings"), flag: RoutePlaces.Pedestrians },
                    { name: "tunnels", label: qsTr("Show tunnels"), flag: RoutePlaces.Tunnels }
                ]
                delegate: QQC.SwitchDelegate {
                    required property var modelData
                    objectName: "visibleRouteAlarm-" + modelData.name
                    Layout.fillWidth: true
                    visible: page.routePlaces.showAlarms
                    text: modelData.label
                    checked: (page.routePlaces.visibleAlarmTypes & modelData.flag) !== 0
                    onClicked: page.routePlaces.setVisibleAlarmType(modelData.flag, checked)
                }
            }

            QQC.Label {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                visible: !page.routePlaces.poiBusy && results.count === 0
                         && (page.routePlaces.showWaypoints || page.routePlaces.showFavorites || page.routePlaces.poiFilter !== ""
                             || page.routePlaces.showAlarms)
                wrapMode: Text.Wrap
                text: qsTr("Nothing to show along the route.")
            }
        }

        delegate: RowLayout {
            id: row
            required property int index
            required property var modelData
            readonly property string objectPrefix: modelData.waypoint ? "routeWaypoint-"
                                                       : modelData.favorite ? "routeFavorite-"
                                                       : modelData.alarm ? "routeAlarm-" : "routePoi-"
            readonly property string detail: modelData.length > 0 ? qsTr("%1 m long").arg(Math.round(modelData.length))
                    : modelData.deviation < 1 ? qsTr("On the route")
                    : modelData.right ? qsTr("%1 m to the right").arg(Math.round(modelData.deviation))
                                      : qsTr("%1 m to the left").arg(Math.round(modelData.deviation))
            readonly property string subtitle: modelData.routeDistance
                    ? modelData.routeDistance + " · " + detail : detail
            width: results.width

            QQC.ItemDelegate {
                objectName: row.objectPrefix + row.index
                Layout.fillWidth: true
                text: row.modelData.title
                Accessible.description: row.subtitle
                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing
                    QQC.Label {
                        Layout.fillWidth: true
                        text: row.modelData.title
                        elide: Text.ElideRight
                    }
                    QQC.Label {
                        objectName: row.objectPrefix + row.index + "-detail"
                        Layout.fillWidth: true
                        text: row.subtitle
                        wrapMode: Text.Wrap
                    }
                }
                onClicked: page.placeChosen(row.modelData.location, row.modelData.title,
                                            row.modelData.group, row.modelData.favorite)
            }

            QQC.ToolButton {
                objectName: "dismiss" + row.objectPrefix.charAt(0).toUpperCase() + row.objectPrefix.slice(1) + row.index
                Layout.minimumHeight: Kirigami.Units.gridUnit * 2
                text: qsTr("Remove")
                Accessible.name: qsTr("Remove %1 from route list").arg(row.modelData.title)
                                 + (row.modelData.routeDistance ? ", " + row.modelData.routeDistance : "")
                onClicked: page.routePlaces.dismiss(row.index)
            }
        }
    }
}

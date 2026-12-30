import QtQuick
import org.kde.kirigami as Kirigami

PointHandler {
    id: guard
    acceptedDevices: PointerDevice.TouchScreen
    property point origin
    property bool swiped: false

    onActiveChanged: {
        if (active) {
            origin = point.scenePosition
            swiped = false
        } else {
            Qt.callLater(() => guard.swiped = false)
        }
    }
    onPointChanged: {
        const dx = point.scenePosition.x - origin.x
        const dy = point.scenePosition.y - origin.y
        if (active && Math.abs(dy) > Kirigami.Units.gridUnit && Math.abs(dy) > Math.abs(dx))
            swiped = true
    }
}

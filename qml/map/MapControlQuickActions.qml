import QtQuick

QtObject {
    required property var mapView

    function keyboardPan(action) {
        const offsets = { scrollUp: [0, 1], scrollDown: [0, -1],
                          scrollLeft: [1, 0], scrollRight: [-1, 0] }
        if (!offsets[action])
            return false
        const center = Qt.point(mapView.width / 2, mapView.height / 2)
        mapView.beginGesture(center)
        mapView.moveGesture(Qt.point(center.x + offsets[action][0] * mapView.width / 4,
                                     center.y + offsets[action][1] * mapView.height / 4))
        mapView.endGesture()
        return true
    }

    function dispatch(action, id) {
        switch (action) {
        case "daynight.switch": mapView.toggleDayNight(); break
        case "map.scroll.up":
        case "map.scroll.down":
        case "map.scroll.left":
        case "map.scroll.right": {
            const offsets = { "map.scroll.up": [0, 200], "map.scroll.down": [0, -200],
                              "map.scroll.left": [200, 0], "map.scroll.right": [-200, 0] }
            const center = Qt.point(mapView.width / 2, mapView.height / 2)
            const dx = offsets[id][0]
            const dy = offsets[id][1]
            mapView.beginGesture(Qt.point(center.x - dx / 2, center.y - dy / 2))
            mapView.moveGesture(Qt.point(center.x + dx / 2, center.y + dy / 2))
            mapView.endGesture()
            break
        }
        case "tilt": mapView.toggleTilt(); break
        case "zoomIn": mapView.zoomAt(Qt.point(mapView.width / 2, mapView.height / 2), 1); break
        case "zoomOut": mapView.zoomAt(Qt.point(mapView.width / 2, mapView.height / 2), -1); break
        case "myLocation": mapView.location?.recenter(); break
        default: return false
        }
        return true
    }
}

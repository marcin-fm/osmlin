pragma Translator: "OfflineMapsPage"
pragma ComponentBehavior: Bound

import QtQuick
import Osmlin

QtObject {
    id: controller

    required property MapDownloads downloads
    property bool selectionMode: false
    property var selectedMaps: []
    property string batchResult: ""

    function setSelectionMode(enabled) {
        selectionMode = enabled
        selectedMaps = []
    }

    function selectedIndex(name, backedUp) {
        return selectedMaps.findIndex(item => item.name === name && item.backedUp === backedUp)
    }

    function toggleSelection(name, backedUp) {
        let items = selectedMaps.slice()
        const index = selectedIndex(name, backedUp)
        if (index < 0)
            items.push({name: name, backedUp: backedUp})
        else
            items.splice(index, 1)
        selectedMaps = items
    }

    function runBatch(operation) {
        const targets = selectedMaps.filter(item => operation === MapDownloads.Delete
            || item.backedUp === (operation === MapDownloads.Restore))
        const result = downloads.changeLocalMaps(targets, operation)
        selectedMaps = selectedMaps.filter(item => !result.succeeded.some(done =>
            done.name === item.name && done.backedUp === item.backedUp))
        const count = result.succeeded.length
        if (result.failures.length) {
            batchResult = qsTr("%1 succeeded; %2 failed:\n%3").arg(count).arg(result.failures.length)
                .arg(result.failures.map(item => item.name + ": " + item.error).join("\n"))
        } else {
            batchResult = count === 1 ? qsTr("1 map processed.") : qsTr("%Ln maps processed.", "", count)
        }
    }
}

pragma ComponentBehavior: Bound

import QtQuick

Connections {
    required property var selection
    required property var searchWorkflow
    required property var favoriteDialog
    required property var waypointEditor
    required property var editingWorkflow
    target: selection
    function onSearchNearbyRequested(coordinates) {
        searchWorkflow.openNearbySearch(coordinates)
    }
    function onFavoriteRequested() {
        favoriteDialog.showFor(selection.location, selection.placeName, "", "")
    }
    function onTrackWaypointRequested() {
        waypointEditor.showFor(selection.location, selection.placeName, selection.detail,
                               selection.waypointFile, selection.trackWaypoint)
    }
    function onOsmNoteRequested() {
        editingWorkflow.newNote(selection.location)
    }
    function onOsmPoiRequested() {
        editingWorkflow.editPoi(selection.location, selection.osmPoi)
    }
    function onOsmPoiDeletionRequested() {
        editingWorkflow.deletePoi(selection.location, selection.osmPoi)
    }
}

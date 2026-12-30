pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: media
    required property MediaNotes notes
    required property var favorites
    required property bool active
    required property var layers
    required property var mapView
    required property point sortReference
    readonly property alias notesAction: mediaNotesAction
    signal dismissRequested()

    function openNote(id) {
        if (!active || notes.details(id).id === undefined)
            return
        dismissRequested()
        layers.push(mediaNotesPage, { noteId: id })
    }

    Kirigami.Action {
        id: mediaNotesAction
        objectName: "mediaNotesAction"
        text: qsTranslate("Main", "Audio/video notes")
        icon.name: "camera-photo"
        visible: media.active
        onTriggered: media.layers.push(mediaNotesPage)
    }

    Component {
        id: mediaNotesPage
        MediaNotesPage {
            mediaNotes: media.notes
            favorites: media.favorites
            sortReference: media.sortReference
            onCloseRequested: media.layers.pop()
            onMapRequested: location => {
                media.layers.clear()
                media.mapView.showPlace(location)
            }
        }
    }

}

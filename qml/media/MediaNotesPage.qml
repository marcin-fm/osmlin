pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMultimedia
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "mediaNotesPage"

    required property MediaNotes mediaNotes
    required property point sortReference
    property var favorites
    property alias noteId: mediaViewer.noteId
    property alias selecting: mediaSelection.selecting
    property alias selectedIds: mediaSelection.selectedIds
    property alias selectionNotes: mediaSelection.selectionNotes
    readonly property alias libraryNotes: mediaSelection.libraryNotes
    property alias selectionDeleteError: mediaSelection.deleteError
    property var favoriteSummaries: ({})
    property var collapsedGroups: []
    property string returnNoteId: ""
    property bool restorePending: false
    readonly property bool grouped: mediaNotes.grouped
    readonly property bool gridPortrait: height >= width
    readonly property int gridColumns: gridPinch.previewColumns
        || (gridPortrait ? mediaNotes.portraitGridColumns : mediaNotes.landscapeGridColumns)
        || (gridPortrait ? 2 : 4)
    readonly property var mediaTypes: ["Photo", "Video", "Audio"]
    readonly property var visibleNotes: {
        const notes = libraryNotes
        if (!grouped)
            return notes
        let ordered = []
        for (const type of mediaTypes) {
            if (!collapsedGroups.includes(type))
                ordered = ordered.concat(notes.filter(note => note.type === type))
        }
        return ordered
    }
    function longPressNote(id) {
        mediaSelection.toggle(id)
    }
    function exitSelection() {
        mediaSelection.exit()
    }
    readonly property alias note: mediaViewer.note
    readonly property alias attachedFavorites: mediaViewer.attachedFavorites

    onNoteIdChanged: {
        if (noteId.length) {
            restorePending = false
            returnNoteId = noteId
            Qt.callLater(() => {
                if (page.noteId.length)
                    page.flickable.contentY = page.flickable.originY
            })
        } else if (returnNoteId.length) {
            restorePending = true
            Qt.callLater(() => page.restoreViewedNote())
        }
    }

    function restoreViewedNote() {
        if (!restorePending || noteId.length || !returnNoteId.length)
            return
        const row = libraryContent.findNote(returnNoteId)
        if (!row && visibleNotes.some(note => note.id === returnNoteId))
            return
        if (row) {
            const top = row.mapToItem(page.flickable.contentItem, 0, 0).y
            const bottom = top + row.height
            const libraryBottom = libraryContent.mapToItem(page.flickable.contentItem, 0, libraryContent.height).y
            if (!libraryContent.visible || row.height <= 0 || libraryContent.height <= 0
                    || bottom > libraryBottom + 1
                    || page.flickable.contentHeight + 1 < libraryBottom)
                return
            const current = page.flickable.contentY
            const target = top < current ? top
                         : bottom > current + page.flickable.height ? bottom - page.flickable.height
                         : current
            page.flickable.contentY = Math.max(page.flickable.originY,
                Math.min(target, page.flickable.originY
                         + Math.max(0, page.flickable.contentHeight - page.flickable.height)))
        }
        restorePending = false
        returnNoteId = ""
    }

    Connections {
        target: page.flickable
        function onContentHeightChanged() {
            if (page.restorePending)
                Qt.callLater(() => page.restoreViewedNote())
        }
        function onMovementStarted() {
            page.restorePending = false
            page.returnNoteId = ""
        }
    }

    Connections {
        target: libraryContent
        function onHeightChanged() {
            if (page.restorePending)
                Qt.callLater(() => page.restoreViewedNote())
        }
    }

    onFavoritesChanged: favoriteSummaries = favorites ? favorites.mediaAttachmentSummaries() : ({})

    Connections {
        target: page.favorites ?? null
        function onLocationsChanged() {
            page.favoriteSummaries = page.favorites ? page.favorites.mediaAttachmentSummaries() : ({})
        }
    }

    signal closeRequested
    signal mapRequested(point location)

    MediaNoteSelection {
        id: mediaSelection
        mediaNotes: page.mediaNotes
        pageOwner: page
    }

    QQC.Menu {
        id: libraryItemMenu
        objectName: "mediaLibraryItemMenu"
        property string targetId: ""
        QQC.MenuItem {
            objectName: "mediaLibraryShowOnMap"
            text: qsTr("Show on map")
            visible: (page.mediaNotes.notes.find(item => item.id === libraryItemMenu.targetId)?.hasLocation ?? false)
            onTriggered: {
                const current = page.mediaNotes.notes.find(item => item.id === libraryItemMenu.targetId)
                if (!page.selecting && current && current.hasLocation)
                    page.mapRequested(current.location)
            }
        }
        QQC.MenuItem {
            objectName: "mediaLibraryRename"
            text: qsTr("Rename")
            onTriggered: {
                const current = page.mediaNotes.notes.find(item => item.id === libraryItemMenu.targetId)
                if (!page.selecting && current)
                    renameDialog.openFor(current.id, false)
            }
        }
    }

    title: qsTr("Audio/video notes")
    actions: [
        Kirigami.Action {
            objectName: "mediaNotesBackAction"
            text: page.selecting ? qsTr("Cancel selection") : qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: {
                if (page.selecting)
                    page.exitSelection()
                else
                    page.closeRequested()
            }
        },
        Kirigami.Action {
            text: qsTr("Refresh")
            icon.name: "view-refresh"
            onTriggered: page.mediaNotes.refresh()
        }
    ]

    Component.onCompleted: {
        favoriteSummaries = favorites ? favorites.mediaAttachmentSummaries() : ({})
        mediaNotes.setSortReference(sortReference)
        mediaNotes.refresh()
    }
    onSortReferenceChanged: mediaNotes?.setSortReference(sortReference)
    PinchHandler {
        id: gridPinch
        objectName: "mediaGridPinch"
        parent: page.flickable
        target: null
        enabled: page.visible && !page.noteId.length && page.mediaNotes.gridView
        grabPermissions: PointerHandler.CanTakeOverFromItems | PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
        property int startingColumns: 0
        property int previewColumns: 0
        property bool portrait: true
        onActiveChanged: {
            if (active) {
                portrait = page.gridPortrait
                startingColumns = page.gridColumns
            } else {
                if (previewColumns && previewColumns !== startingColumns) {
                    if (portrait)
                        page.mediaNotes.portraitGridColumns = previewColumns
                    else
                        page.mediaNotes.landscapeGridColumns = previewColumns
                }
                previewColumns = 0
            }
        }
        onUpdated: {
            if (active) {
                const minimum = portrait ? 2 : 4
                const maximum = portrait ? 5 : 8
                previewColumns = Math.max(minimum, Math.min(maximum,
                    Math.round(startingColumns / activeScale)))
            }
        }
    }
    QQC.Dialog {
        id: attachDialog
        objectName: "attachMediaFavoriteDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Attach to favorite")
        property var targets: []
        onOpened: targets = page.favorites ? page.favorites.mediaAttachmentTargets() : []
        contentItem: ColumnLayout {
            QQC.Label {
                visible: attachDialog.targets.length === 0
                text: qsTr("No favorites available.")
            }
            QQC.ComboBox {
                id: favoritePicker
                objectName: "mediaFavoritePicker"
                Layout.fillWidth: true
                model: attachDialog.targets.map(target => target.name + (target.group ? " · " + target.group : ""))
                visible: model.length > 0
            }
            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: text.length > 0
                text: page.mediaNotes.error
                type: Kirigami.MessageType.Error
            }
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            onRejected: attachDialog.reject()
            QQC.Button {
                objectName: "confirmAttachMediaFavorite"
                text: qsTr("Attach")
                enabled: favoritePicker.currentIndex >= 0
                onClicked: {
                    const target = attachDialog.targets[favoritePicker.currentIndex]
                    const original = Object.assign({}, target)
                    delete original.row
                    if (page.mediaNotes.attachToFavorite(page.noteId, target.row, original))
                        attachDialog.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: deleteSelectionDialog
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Delete selected notes?")
        contentItem: QQC.Label {
            text: qsTr("Delete %1 selected media notes and remove their favorite attachments?").arg(page.selectedIds.length)
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            onRejected: deleteSelectionDialog.reject()
            QQC.Button {
                objectName: "confirmDeleteMediaSelection"
                text: qsTr("Delete")
                onClicked: {
                    mediaSelection.deleteSelected((id, error) => qsTr("%1: %2").arg(id).arg(error))
                    deleteSelectionDialog.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: renameDialog
        objectName: "mediaRenameDialog"
        property string targetId: ""
        property bool fromViewer: false
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 22)
        modal: true
        focus: true
        title: qsTr("Rename media note")
        function openFor(id, viewer) {
            targetId = id
            fromViewer = viewer
            open()
        }
        onOpened: {
            const target = page.mediaNotes.notes.find(item => item.id === targetId)
            description.text = target?.description ?? ""
            description.forceActiveFocus()
            description.selectAll()
        }

        function rename() {
            if (!page.mediaNotes.notes.some(item => item.id === targetId)) {
                close()
                return
            }
            const id = page.mediaNotes.renameNote(targetId, description.text)
            if (id.length) {
                if (fromViewer && page.noteId === targetId)
                    page.noteId = id
                close()
            }
        }

        contentItem: ColumnLayout {
            QQC.TextField {
                id: description
            objectName: "mediaNoteDescription"
                Layout.fillWidth: true
                placeholderText: qsTr("Name")
                Accessible.name: placeholderText
                onAccepted: renameDialog.rename()
            }
            Kirigami.InlineMessage {
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                visible: text.length > 0
                text: page.mediaNotes.error
            }
        }
        footer: QQC.DialogButtonBox {
            onRejected: renameDialog.reject()
            QQC.Button {
                objectName: "cancelMediaNoteRename"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "confirmMediaNoteRename"
                text: qsTr("Rename")
                onClicked: renameDialog.rename()
            }
        }
    }

    QQC.Dialog {
        id: deleteDialog
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Delete media note?")
        contentItem: QQC.Label {
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: page.attachedFavorites.length
                ? qsTr("Delete “%1” and remove it from its attached favorites?").arg(page.note?.title ?? "")
                : qsTr("Delete “%1” from the media notes library?").arg(page.note?.title ?? "")
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            onRejected: deleteDialog.reject()
            QQC.Button {
                objectName: "confirmMediaNoteDelete"
                text: qsTr("Delete")
                onClicked: {
                    mediaViewer.stopPlayback()
                    if (page.mediaNotes.removeNote(page.noteId))
                        page.noteId = ""
                    deleteDialog.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: detachDialog
        objectName: "detachMediaFavoriteDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Detach from favorite?")
        property string mediaId
        property var favorite: null
        property string error: ""
        onAboutToShow: error = ""
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Remove the link to %1? The media file will be kept.")
                    .arg(detachDialog.favorite?.name ?? "")
                wrapMode: Text.Wrap
            }
            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: text.length > 0
                text: detachDialog.error
                type: Kirigami.MessageType.Error
            }
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            onRejected: detachDialog.reject()
            QQC.Button {
                objectName: "confirmDetachMediaFavorite"
                text: qsTr("Detach")
                onClicked: {
                    if (page.mediaNotes.detachFromFavorite(detachDialog.mediaId, detachDialog.favorite.id))
                        detachDialog.close()
                    else
                        detachDialog.error = page.mediaNotes.error
                }
            }
        }
    }

    FileDialog {
        id: importPicker
        objectName: "importMediaNotePicker"
        title: qsTr("Import a photo, audio, or video note")
        onAccepted: page.mediaNotes.importFile(selectedFile)
    }

    FileDialog {
        id: saveCopyPicker
        objectName: "saveMediaNotePicker"
        title: qsTr("Save a copy of the media note")
        fileMode: FileDialog.SaveFile
        onAccepted: page.mediaNotes.saveCopy(page.noteId, selectedFile)
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            objectName: "mediaNotesError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            visible: text.length > 0
            text: page.selectionDeleteError && page.mediaNotes.error
                  && !page.selectionDeleteError.endsWith(page.mediaNotes.error)
                ? page.selectionDeleteError + "\n" + page.mediaNotes.error
                : page.selectionDeleteError || page.mediaNotes.error
        }

        MediaNoteViewer {
            id: mediaViewer
            Layout.fillWidth: true
            visible: page.noteId.length > 0
            mediaNotes: page.mediaNotes
            favorites: page.favorites
            visibleNotes: page.visibleNotes
            fallbackNotes: page.mediaNotes.notes
            pageVisible: page.visible
            onMapRequested: location => page.mapRequested(location)
            onRenameRequested: (id, fromViewer) => renameDialog.openFor(id, fromViewer)
            onDeleteRequested: deleteDialog.open()
            onAttachRequested: attachDialog.open()
            onDetachRequested: (mediaId, favorite) => {
                detachDialog.mediaId = mediaId
                detachDialog.favorite = favorite
                detachDialog.open()
            }
            onSaveCopyRequested: source => {
                saveCopyPicker.selectedFile = source
                saveCopyPicker.open()
            }
        }

        ColumnLayout {
            id: libraryContent
            Layout.fillWidth: true
            visible: page.noteId.length === 0

            function findNote(id) {
                for (let i = 0; i < groups.count; ++i) {
                    const group = groups.itemAt(i)
                    if (!group)
                        continue
                    for (let j = 0; j < group.noteRepeater.count; ++j) {
                        const row = group.noteRepeater.itemAt(j)
                        if (row && row.modelData.id === id)
                            return row
                    }
                }
                return null
            }

            QQC.Switch {
                objectName: "showMediaNotes"
                text: qsTr("Show notes on map")
                checked: page.mediaNotes.showOnMap
                onToggled: page.mediaNotes.showOnMap = checked
            }

            QQC.ComboBox {
                objectName: "mediaNotesSort"
                Layout.fillWidth: true
                model: [qsTr("Name A–Z"), qsTr("Name Z–A"), qsTr("Last modified"),
                        qsTr("Size: large to small"), qsTr("Size: small to large"),
                        qsTr("Newest first"), qsTr("Oldest first"), qsTr("Nearest"),
                        qsTr("Longest first"), qsTr("Shortest first")]
                currentIndex: page.mediaNotes.sortMode
                onActivated: page.mediaNotes.sortMode = currentIndex
                Accessible.name: qsTr("Sort media notes")
            }

            QQC.Button {
                objectName: "importMediaNote"
                text: qsTr("Import media note…")
                icon.name: "document-open"
                onClicked: importPicker.open()
            }
            QQC.Switch {
                objectName: "groupMediaNotes"
                text: qsTr("Group by media type")
                checked: page.grouped
                onToggled: page.mediaNotes.grouped = checked
            }
            QQC.Switch {
                objectName: "mediaNotesGridView"
                text: qsTr("Grid view")
                checked: page.mediaNotes.gridView
                onToggled: page.mediaNotes.gridView = checked
            }
            Flow {
                objectName: "mediaSelectionActions"
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing
                QQC.Button {
                    objectName: "selectMediaNotes"
                    text: page.selecting ? qsTr("Cancel selection") : qsTr("Select")
                    onClicked: {
                        if (page.selecting)
                            page.exitSelection()
                        else
                            mediaSelection.enter(page.mediaNotes.notes)
                    }
                }
                QQC.Button {
                    objectName: "selectAllMediaNotes"
                    visible: page.selecting
                    enabled: page.libraryNotes.length > 0
                    text: mediaSelection.allNotesSelected ? qsTr("Deselect all") : qsTr("Select all")
                    onClicked: mediaSelection.toggleAll()
                }
                QQC.Button {
                    objectName: "shareMediaSelection"
                    visible: page.selecting
                    enabled: page.selectedIds.length > 0
                    text: qsTr("Share by email…")
                    onClicked: mediaSelection.share()
                }
                QQC.Button {
                    objectName: "deleteMediaSelection"
                    visible: page.selecting
                    enabled: page.selectedIds.length > 0
                    text: qsTr("Delete")
                    onClicked: deleteSelectionDialog.open()
                }
            }

            QQC.Label {
                Layout.fillWidth: true
                visible: page.libraryNotes.length === 0
                wrapMode: Text.Wrap
                text: qsTr("No audio, video, or photo notes.")
            }

            Repeater {
                id: groups
                model: page.grouped ? page.mediaTypes : [""]
                delegate: ColumnLayout {
                    id: mediaGroup
                    required property string modelData
                    Layout.fillWidth: true
                    readonly property var entries: page.libraryNotes.filter(
                        note => !modelData.length || note.type === modelData)
                    readonly property bool collapsed: page.collapsedGroups.includes(modelData)
                    readonly property alias noteRepeater: notesRepeater

                    QQC.ItemDelegate {
                        objectName: "mediaGroup-" + mediaGroup.modelData
                        Layout.fillWidth: true
                        visible: mediaGroup.modelData.length > 0 && mediaGroup.entries.length > 0
                        text: mediaGroup.modelData === "Photo" ? qsTr("Photos")
                            : mediaGroup.modelData === "Audio" ? qsTr("Audio") : qsTr("Videos")
                        font.bold: true
                        icon.name: mediaGroup.collapsed ? "go-next" : "go-down"
                        Accessible.description: mediaGroup.collapsed ? qsTr("Expand group") : qsTr("Collapse group")
                        onClicked: {
                            const type = mediaGroup.modelData
                            page.collapsedGroups = mediaGroup.collapsed
                                ? page.collapsedGroups.filter(group => group !== type)
                                : page.collapsedGroups.concat([type])
                        }
                    }
                    GridLayout {
                        id: noteLayout
                        objectName: "mediaNotesGrid"
                        Layout.fillWidth: true
                        columns: page.mediaNotes.gridView ? page.gridColumns : 1
                        uniformCellWidths: true
                        columnSpacing: Kirigami.Units.smallSpacing
                        Repeater {
                            id: notesRepeater
                            model: mediaGroup.collapsed ? [] : mediaGroup.entries
                            delegate: QQC.ItemDelegate {
                                id: noteRow
                                required property int index
                                required property var modelData
                                objectName: "mediaNote-" + index
                                Layout.fillWidth: true
                                readonly property bool selected: page.selectedIds.includes(modelData.id)
                                readonly property var attachment: page.favoriteSummaries[page.mediaNotes.attachmentKey(modelData.id)]
                                leftPadding: !page.mediaNotes.gridView && mirrored && moreButton.visible
                                    ? moreButton.width + Kirigami.Units.smallSpacing : padding
                                rightPadding: !page.mediaNotes.gridView && !mirrored && moreButton.visible
                                    ? moreButton.width + Kirigami.Units.smallSpacing : padding
                                text: (page.selecting ? (selected ? "☑ " : "☐ ") : "") + modelData.title
                                icon.name: modelData.icon
                                Accessible.description: page.selecting
                                    ? (selected ? qsTr("Selected") : qsTr("Not selected")) : ""
                                QQC.ToolButton {
                                    id: moreButton
                                    z: 1
                                    objectName: "mediaNoteMenu-" + noteRow.modelData.id
                                    x: noteRow.mirrored ? 0 : noteRow.width - width
                                    y: page.mediaNotes.gridView ? 0 : (parent.height - height) / 2
                                    visible: !page.selecting
                                    text: "⋮"
                                    background: Rectangle {
                                        visible: page.mediaNotes.gridView
                                        color: moreButton.palette.button
                                        radius: Kirigami.Units.smallSpacing
                                    }
                                    Accessible.name: qsTr("Actions for %1").arg(noteRow.modelData.title)
                                    onClicked: {
                                        libraryItemMenu.targetId = noteRow.modelData.id
                                        libraryItemMenu.popup(moreButton)
                                    }
                                }
                                contentItem: ColumnLayout {
                                    Image {
                                        objectName: "mediaNoteThumbnail-" + noteRow.index
                                        visible: page.mediaNotes.gridView && noteRow.modelData.type === "Photo"
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: visible ? Kirigami.Units.gridUnit * 5 : 0
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        sourceSize: Qt.size(240, 160)
                                        source: visible ? page.mediaNotes.localUrl(noteRow.modelData.id) : ""
                                    }
                                    QQC.Label {
                                        objectName: "mediaNoteTitle-" + noteRow.index
                                        Layout.fillWidth: true
                                        text: noteRow.text
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    QQC.Label {
                                        objectName: "mediaNoteDescription-" + noteRow.index
                                        Layout.fillWidth: true
                                        visible: !page.mediaNotes.gridView
                                        readonly property string dateText: noteRow.modelData.created
                                            ? Qt.formatDate(noteRow.modelData.created, Qt.DefaultLocaleShortDate) : ""
                                        readonly property string sizeText: noteRow.modelData.size > 0
                                            ? Qt.locale().formattedDataSize(noteRow.modelData.size) : ""
                                        readonly property string durationText: {
                                            const seconds = Math.floor(noteRow.modelData.duration / 1000)
                                            if (noteRow.modelData.duration <= 0)
                                                return ""
                                            const minutes = Math.floor(seconds / 60)
                                            const tail = String(seconds % 60).padStart(2, "0")
                                            return minutes < 60
                                                ? String(minutes).padStart(2, "0") + ":" + tail
                                                : Math.floor(minutes / 60) + ":" + String(minutes % 60).padStart(2, "0") + ":" + tail
                                        }
                                        readonly property string metadataText: (page.mediaNotes.sortMode === MediaNotes.LongestFirst
                                               || page.mediaNotes.sortMode === MediaNotes.ShortestFirst
                                               ? [durationText, dateText, sizeText]
                                               : page.mediaNotes.sortMode === MediaNotes.SizeAscending
                                               || page.mediaNotes.sortMode === MediaNotes.SizeDescending
                                               ? [sizeText, dateText, durationText] : [dateText, sizeText, durationText])
                                             .filter(value => value.length > 0).join(" • ")
                                        text: [noteRow.modelData.distanceText || "", metadataText]
                                            .filter(value => value.length > 0).join(" | ")
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                    }
                                    QQC.Label {
                                        objectName: "mediaNoteAttachment-" + noteRow.index
                                        Layout.fillWidth: true
                                        visible: !!noteRow.attachment
                                        text: noteRow.attachment
                                            ? noteRow.attachment.name
                                                + (noteRow.attachment.count > 1 ? " +" + (noteRow.attachment.count - 1) : "")
                                            : ""
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                    }
                                }
                                onClicked: {
                                    if (page.selecting)
                                        mediaSelection.toggle(modelData.id)
                                    else {
                                        if (page.mediaNotes.localUrl(modelData.id).toString().length > 0) {
                                            page.noteId = modelData.id
                                            if (modelData.type === "Audio")
                                                mediaViewer.play()
                                        }
                                    }
                                }
                                onPressAndHold: page.longPressNote(modelData.id)
                            }
                        }
                    }
                }
            }

            QQC.Label {
                objectName: "mediaLibrarySummary"
                Layout.fillWidth: true
                visible: page.libraryNotes.length > 0
                wrapMode: Text.Wrap
                text: {
                    const counts = { Photo: 0, Video: 0, Audio: 0 }
                    let bytes = 0
                    for (const note of page.libraryNotes) {
                        counts[note.type] += 1
                        bytes += note.size
                    }
                    return qsTr("Photos: %1 · Videos: %2 · Audio: %3\nTotal size: %4")
                        .arg(counts.Photo).arg(counts.Video).arg(counts.Audio)
                        .arg(Qt.locale().formattedDataSize(bytes))
                }
            }
        }
    }
}

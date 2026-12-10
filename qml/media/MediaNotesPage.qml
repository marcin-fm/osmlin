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
    property string noteId: ""
    property bool selecting: false
    onSelectingChanged: {
        if (selecting)
            mediaNotes.beginSelection(page)
        else
            mediaNotes.endSelection(page)
    }
    Component.onDestruction: mediaNotes.endSelection(page)
    property var selectedIds: []
    property var selectionNotes: []
    readonly property var libraryNotes: selecting ? selectionNotes : mediaNotes.notes
    property string selectionDeleteError: ""
    property var favoriteSummaries: ({})
    property var collapsedGroups: []
    readonly property bool grouped: mediaNotes.grouped
    readonly property bool gridPortrait: height >= width
    readonly property int gridColumns: gridPinch.previewColumns
        || (gridPortrait ? mediaNotes.portraitGridColumns : mediaNotes.landscapeGridColumns)
        || (gridPortrait ? 4 : 7)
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
    readonly property var viewerNotes: visibleNotes.some(item => item.id === noteId)
        ? visibleNotes : mediaNotes.notes
    readonly property int viewerIndex: viewerNotes.findIndex(item => item.id === noteId)
    readonly property bool allNotesSelected: libraryNotes.length > 0
        && libraryNotes.every(note => selectedIds.includes(note.id))
    function toggleSelection(id) {
        selectedIds = selectedIds.includes(id) ? selectedIds.filter(item => item !== id)
                                                : selectedIds.concat([id])
    }
    function longPressNote(id) {
        if (!selecting) {
            selectionNotes = mediaNotes.notes
            selectedIds = []
            selecting = true
        }
        toggleSelection(id)
    }
    function exitSelection() {
        selecting = false
        selectedIds = []
        selectionNotes = []
        selectionDeleteError = ""
    }
    readonly property var note: {
        // Keep the detail view current after a refresh.
        const items = mediaNotes.notes
        return noteId.length ? items.find(item => item.id === noteId) : undefined
    }
    property var attachedFavorites: []

    function updateAttachments() {
        attachedFavorites = favorites && note ? mediaNotes.attachedFavorites(noteId) : []
    }

    onNoteChanged: updateAttachments()
    onFavoritesChanged: {
        favoriteSummaries = favorites ? favorites.mediaAttachmentSummaries() : ({})
        updateAttachments()
    }

    Connections {
        target: page.favorites ?? null
        function onLocationsChanged() {
            page.favoriteSummaries = page.favorites ? page.favorites.mediaAttachmentSummaries() : ({})
            page.updateAttachments()
        }
    }

    signal closeRequested
    signal mapRequested(point location)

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
    MediaPlayer {
        id: player
        objectName: "mediaNotePlayer"
        property string durationNoteId: ""
        onSourceChanged: durationNoteId = ""
        onMediaStatusChanged: {
            if ((mediaStatus === MediaPlayer.LoadedMedia || mediaStatus === MediaPlayer.BufferingMedia
                    || mediaStatus === MediaPlayer.BufferedMedia || mediaStatus === MediaPlayer.StalledMedia
                    || mediaStatus === MediaPlayer.EndOfMedia)
                    && source.toString() === page.mediaNotes.localUrl(page.noteId).toString())
                durationNoteId = page.noteId
            else if (mediaStatus === MediaPlayer.LoadingMedia || mediaStatus === MediaPlayer.InvalidMedia
                     || mediaStatus === MediaPlayer.NoMedia)
                durationNoteId = ""
        }
        audioOutput: AudioOutput {}
        videoOutput: videoPreview
        source: page.visible && page.note && page.note.type !== "Photo"
            ? page.mediaNotes.localUrl(page.noteId) : ""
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
                    const failed = []
                    const errors = []
                    const deleted = []
                    for (const id of page.selectedIds) {
                        if (!page.mediaNotes.removeNote(id, page)) {
                            failed.push(id)
                            errors.push(qsTr("%1: %2").arg(id).arg(page.mediaNotes.error))
                        } else
                            deleted.push(id)
                    }
                    page.selectionNotes = page.selectionNotes.filter(note => !deleted.includes(note.id))
                    page.selectedIds = failed
                    page.selectionDeleteError = errors.join("\n")
                    if (!failed.length)
                        page.selecting = false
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
                    player.stop()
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

        ColumnLayout {
            Layout.fillWidth: true
            visible: page.noteId.length > 0

            Kirigami.Heading {
                id: nameDetail
                objectName: "mediaNoteName"
                Layout.fillWidth: true
                level: 2
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                readonly property string detailValue: page.note?.title ?? ""
                text: detailValue || qsTr("Note unavailable")
                TapHandler {
                    enabled: nameDetail.detailValue.length > 0
                    onLongPressed: page.mediaNotes.copyDetail(nameDetail.detailValue)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: page.viewerNotes.length > 1 && page.viewerIndex >= 0

                QQC.Button {
                    objectName: "previousMediaNote"
                    text: qsTr("Previous")
                    enabled: page.viewerIndex > 0
                    onClicked: page.noteId = page.viewerNotes[page.viewerIndex - 1].id
                }
                QQC.Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("%1 of %2").arg(page.viewerIndex + 1).arg(page.viewerNotes.length)
                }
                QQC.Button {
                    objectName: "nextMediaNote"
                    text: qsTr("Next")
                    enabled: page.viewerIndex + 1 < page.viewerNotes.length
                    onClicked: page.noteId = page.viewerNotes[page.viewerIndex + 1].id
                }
            }
            QQC.Label {
                objectName: "mediaNoteCreated"
                id: createdDetail
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                readonly property string detailValue: page.note
                    ? page.note.created.toLocaleString(Qt.locale(), Locale.ShortFormat) : ""
                text: detailValue.length ? qsTr("Created: %1").arg(detailValue) : ""
                TapHandler {
                    onLongPressed: page.mediaNotes.copyDetail(createdDetail.detailValue)
                }
            }
            QQC.Label {
                objectName: "mediaNoteDetails"
                id: formatDetail
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                readonly property string detailValue: page.note?.format ?? ""
                visible: detailValue.length > 0
                text: visible ? qsTr("Format: %1").arg(detailValue) : ""
                TapHandler {
                    onLongPressed: page.mediaNotes.copyDetail(formatDetail.detailValue)
                }
            }
            QQC.Label {
                id: sizeDetail
                objectName: "mediaNoteSize"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                readonly property string detailValue: page.note && page.note.size > 0
                    ? Qt.locale().formattedDataSize(page.note.size) : ""
                visible: detailValue.length > 0
                text: visible ? qsTr("Size: %1").arg(detailValue) : ""
                TapHandler {
                    onLongPressed: page.mediaNotes.copyDetail(sizeDetail.detailValue)
                }
            }
            QQC.Button {
                objectName: "mediaNoteLocation"
                Layout.fillWidth: true
                visible: page.note?.hasLocation ?? false
                text: visible ? qsTr("Latitude: %1, Longitude: %2")
                    .arg(page.note.location.y.toFixed(5)).arg(page.note.location.x.toFixed(5)) : ""
                onClicked: page.mapRequested(page.note.location)
            }
            Item {
                id: photoViewport
                objectName: "mediaPhotoViewport"
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 12
                visible: page.note?.type === "Photo"
                clip: true
                property real zoom: 1
                property real panX: 0
                property real panY: 0
                readonly property real maxPanX: Math.max(0, (photoPreview.paintedWidth * zoom - width) / 2)
                readonly property real maxPanY: Math.max(0, (photoPreview.paintedHeight * zoom - height) / 2)
                function clampPan() {
                    panX = Math.max(-maxPanX, Math.min(maxPanX, panX))
                    panY = Math.max(-maxPanY, Math.min(maxPanY, panY))
                }
                NumberAnimation {
                    id: zoomAnimation
                    objectName: "mediaPhotoZoomAnimation"
                    target: photoViewport
                    property: "zoom"
                    duration: 400
                    easing.type: Easing.InOutSine
                    property real startZoom
                    property real startX
                    property real startY
                    property real endX
                    property real endY
                    onRunningChanged: if (!running) photoViewport.clampPan()
                }
                onZoomChanged: {
                    if (zoomAnimation.running) {
                        const fraction = (zoom - zoomAnimation.startZoom)
                            / (zoomAnimation.to - zoomAnimation.startZoom)
                        panX = zoomAnimation.startX + fraction * (zoomAnimation.endX - zoomAnimation.startX)
                        panY = zoomAnimation.startY + fraction * (zoomAnimation.endY - zoomAnimation.startY)
                        clampPan()
                    }
                }
                onMaxPanXChanged: clampPan()
                onMaxPanYChanged: clampPan()
                Connections {
                    target: page
                    function onNoteIdChanged() {
                        zoomAnimation.stop()
                        photoViewport.zoom = 1
                        photoViewport.panX = 0
                        photoViewport.panY = 0
                    }
                }
                Image {
                    id: photoPreview
                    objectName: "mediaNotePhotoPreview"
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                    scale: photoViewport.zoom
                    transform: Translate { x: photoViewport.panX; y: photoViewport.panY }
                    source: photoViewport.visible ? page.mediaNotes.localUrl(page.noteId) : ""
                }
                PinchHandler {
                    target: null
                    enabled: photoPreview.status === Image.Ready
                    grabPermissions: PointerHandler.CanTakeOverFromItems | PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
                    property real startZoom: 1
                    onActiveChanged: if (active) {
                        zoomAnimation.stop()
                        startZoom = photoViewport.zoom
                    }
                    onUpdated: photoViewport.zoom = Math.max(1, Math.min(3, startZoom * activeScale))
                }
                TapHandler {
                    enabled: photoPreview.status === Image.Ready
                    onDoubleTapped: function(point) {
                        zoomAnimation.stop()
                        zoomAnimation.startZoom = photoViewport.zoom
                        zoomAnimation.startX = photoViewport.panX
                        zoomAnimation.startY = photoViewport.panY
                        if (photoViewport.zoom !== 1) {
                            zoomAnimation.to = 1
                            zoomAnimation.endX = 0
                            zoomAnimation.endY = 0
                        } else {
                            const ratio = 3 / photoViewport.zoom
                            zoomAnimation.to = 3
                            zoomAnimation.endX = (photoViewport.width / 2 - point.position.x + photoViewport.panX) * ratio
                            zoomAnimation.endY = (photoViewport.height / 2 - point.position.y + photoViewport.panY) * ratio
                        }
                        zoomAnimation.start()
                    }
                }
                DragHandler {
                    target: null
                    enabled: photoPreview.status === Image.Ready && photoViewport.zoom > 1
                    grabPermissions: PointerHandler.CanTakeOverFromItems | PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
                    property real startX: 0
                    property real startY: 0
                    onActiveChanged: if (active) {
                        zoomAnimation.stop()
                        startX = photoViewport.panX
                        startY = photoViewport.panY
                    }
                    onTranslationChanged: {
                        photoViewport.panX = startX + translation.x
                        photoViewport.panY = startY + translation.y
                        photoViewport.clampPan()
                    }
                }
            }
            Kirigami.InlineMessage {
                objectName: "mediaPhotoError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                visible: photoViewport.visible && photoPreview.status === Image.Error
                text: qsTr("Could not display this photo.")
            }
            QQC.Label {
                objectName: "mediaNoteResolution"
                id: resolutionDetail
                Layout.fillWidth: true
                readonly property var resolution: photoPreview.visible && photoPreview.status === Image.Ready
                    ? photoPreview.sourceSize : videoPreview.visible && player.durationNoteId === page.noteId
                    ? player.metaData.value(MediaMetaData.Resolution) : undefined
                visible: !!resolution && resolution.width > 0 && resolution.height > 0
                readonly property string detailValue: visible
                    ? "%1 × %2".arg(resolution.width).arg(resolution.height) : ""
                text: detailValue.length ? qsTr("Resolution: %1").arg(detailValue) : ""
                TapHandler {
                    onLongPressed: page.mediaNotes.copyDetail(resolutionDetail.detailValue)
                }
            }
            VideoOutput {
                id: videoPreview
                objectName: "mediaNoteVideoPreview"
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 12
                fillMode: VideoOutput.PreserveAspectFit
                visible: page.note?.type === "Video"
            }
            QQC.Label {
                id: durationDetail
                objectName: "mediaNoteDuration"
                Layout.fillWidth: true
                readonly property var durationValue: page.note && page.note.type !== "Photo"
                    && player.durationNoteId === page.noteId
                    ? player.metaData.value(MediaMetaData.Duration) : undefined
                readonly property string detailValue: page.mediaNotes.formatDuration(durationValue)
                visible: detailValue.length > 0
                text: visible ? qsTr("Duration: %1").arg(detailValue) : ""
                TapHandler {
                    onLongPressed: {
                        if (durationDetail.visible && durationDetail.detailValue.length > 0)
                            page.mediaNotes.copyDetail(durationDetail.detailValue)
                    }
                }
            }
            QQC.Button {
                objectName: "openMediaNote"
                visible: page.note !== undefined
                text: page.note?.type !== "Photo"
                    ? (player.playbackState === MediaPlayer.PlayingState ? qsTr("Pause") : qsTr("Play"))
                    : qsTr("Open file")
                icon.name: page.note?.icon ?? ""
                onClicked: {
                    if (page.note?.type === "Photo") {
                        page.mediaNotes.openFile(page.noteId)
                    } else if (player.playbackState === MediaPlayer.PlayingState) {
                        player.pause()
                    } else if (player.source.toString().length > 0) {
                        player.play()
                    }
                }
            }
            QQC.Slider {
                objectName: "mediaNoteSeek"
                Layout.fillWidth: true
                visible: page.note !== undefined && page.note.type !== "Photo"
                enabled: player.seekable && player.duration > 0
                from: 0
                to: Math.max(1, player.duration)
                value: player.position
                onMoved: player.position = value
                Accessible.name: qsTr("Seek media")
            }
            QQC.Label {
                objectName: "mediaNotePlaybackTime"
                visible: page.note !== undefined && page.note.type !== "Photo"
                text: {
                    function clock(ms) {
                        const seconds = Math.floor(ms / 1000)
                        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
                    }
                    return clock(player.position) + " / " + clock(player.duration)
                }
            }
            Kirigami.InlineMessage {
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                visible: player.error !== MediaPlayer.NoError && player.source.toString().length > 0
                objectName: "mediaPlaybackError"
                text: player.errorString
            }
            QQC.Button {
                objectName: "saveMediaNoteCopy"
                visible: page.note !== undefined
                text: qsTr("Save a copy…")
                icon.name: "document-save-as"
                onClicked: {
                    const source = page.mediaNotes.localUrl(page.noteId)
                    if (!source.toString().length)
                        return
                    saveCopyPicker.selectedFile = source
                    saveCopyPicker.open()
                }
            }
            QQC.Button {
                objectName: "shareMediaNote"
                visible: page.note !== undefined
                text: qsTr("Share by email…")
                onClicked: page.mediaNotes.shareNotes([page.noteId])
            }
            QQC.Button {
                objectName: "attachMediaFavorite"
                visible: page.note !== undefined
                text: qsTr("Attach to favorite…")
                enabled: !!page.favorites
                onClicked: attachDialog.open()
            }
            QQC.Button {
                text: qsTr("Attach to track")
                enabled: false
                visible: page.note !== undefined
            }
            QQC.Button {
                objectName: "renameMediaNote"
                visible: page.note !== undefined
                text: qsTr("Rename")
                icon.name: "edit-rename"
                onClicked: renameDialog.openFor(page.noteId, true)
            }
            QQC.Button {
                objectName: "deleteMediaNote"
                visible: page.note !== undefined
                text: qsTr("Delete")
                icon.name: "edit-delete"
                onClicked: deleteDialog.open()
            }
            QQC.Button {
                objectName: "showMediaNoteOnMap"
                visible: page.note?.hasLocation ?? false
                text: qsTr("Show on map")
                icon.name: "map-globe"
                onClicked: page.mapRequested(page.note.location)
            }
            Kirigami.Heading {
                Layout.fillWidth: true
                level: 3
                visible: page.attachedFavorites.length > 0
                text: qsTr("Attached to")
            }
            Repeater {
                model: page.attachedFavorites
                delegate: RowLayout {
                    id: attachment
                    required property var modelData
                    Layout.fillWidth: true
                    QQC.Button {
                        objectName: "mediaAttachedFavorite"
                        Layout.fillWidth: true
                        text: attachment.modelData.group
                            ? qsTr("%1 · %2").arg(attachment.modelData.name).arg(attachment.modelData.group)
                            : attachment.modelData.name
                        onClicked: page.mapRequested(attachment.modelData.location)
                    }
                    QQC.Button {
                        objectName: "detachMediaFavorite"
                        text: qsTr("Detach")
                        Accessible.name: qsTr("Detach from %1").arg(attachment.modelData.name)
                        onClicked: {
                            detachDialog.mediaId = page.noteId
                            detachDialog.favorite = attachment.modelData
                            detachDialog.open()
                        }
                    }
                }
            }
            QQC.Button {
                objectName: "showAllMediaNotes"
                text: qsTr("All notes")
                onClicked: page.noteId = ""
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: page.noteId.length === 0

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
                        else {
                            page.selectionNotes = page.mediaNotes.notes
                            page.selecting = true
                        }
                    }
                }
                QQC.Button {
                    objectName: "selectAllMediaNotes"
                    visible: page.selecting
                    enabled: page.libraryNotes.length > 0
                    text: page.allNotesSelected ? qsTr("Deselect all") : qsTr("Select all")
                    onClicked: page.selectedIds = page.allNotesSelected
                        ? [] : page.libraryNotes.map(note => note.id)
                }
                QQC.Button {
                    objectName: "shareMediaSelection"
                    visible: page.selecting
                    enabled: page.selectedIds.length > 0
                    text: qsTr("Share by email…")
                    onClicked: {
                        page.selectionDeleteError = ""
                        if (page.mediaNotes.shareNotes(page.selectedIds)) {
                            page.selectedIds = []
                            page.selecting = false
                        }
                    }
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
                model: page.grouped ? page.mediaTypes : [""]
                delegate: ColumnLayout {
                    id: mediaGroup
                    required property string modelData
                    Layout.fillWidth: true
                    readonly property var entries: page.libraryNotes.filter(
                        note => !modelData.length || note.type === modelData)
                    readonly property bool collapsed: page.collapsedGroups.includes(modelData)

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
                            model: mediaGroup.collapsed ? [] : mediaGroup.entries
                            delegate: QQC.ItemDelegate {
                                id: noteRow
                                required property int index
                                required property var modelData
                                objectName: "mediaNote-" + index
                                Layout.fillWidth: true
                                readonly property bool selected: page.selectedIds.includes(modelData.id)
                                readonly property var attachment: page.favoriteSummaries[page.mediaNotes.attachmentKey(modelData.id)]
                                leftPadding: mirrored && moreButton.visible
                                    ? moreButton.width + Kirigami.Units.smallSpacing : padding
                                rightPadding: !mirrored && moreButton.visible
                                    ? moreButton.width + Kirigami.Units.smallSpacing : padding
                                text: (page.selecting ? (selected ? "☑ " : "☐ ") : "") + modelData.title
                                icon.name: modelData.icon
                                Accessible.description: page.selecting
                                    ? (selected ? qsTr("Selected") : qsTr("Not selected")) : ""
                                QQC.ToolButton {
                                    id: moreButton
                                    objectName: "mediaNoteMenu-" + noteRow.modelData.id
                                    x: noteRow.mirrored ? 0 : noteRow.width - width
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: !page.selecting
                                    text: "⋮"
                                    Accessible.name: qsTr("Actions for %1").arg(noteRow.modelData.title)
                                    onClicked: {
                                        libraryItemMenu.targetId = noteRow.modelData.id
                                        libraryItemMenu.popup(moreButton)
                                    }
                                }
                                contentItem: ColumnLayout {
                                    Image {
                                        visible: page.mediaNotes.gridView && noteRow.modelData.type === "Photo"
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: visible ? Kirigami.Units.gridUnit * 5 : 0
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        sourceSize: Qt.size(240, 160)
                                        source: visible ? page.mediaNotes.localUrl(noteRow.modelData.id) : ""
                                    }
                                    QQC.Label {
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
                                        page.toggleSelection(modelData.id)
                                    else {
                                        if (page.mediaNotes.localUrl(modelData.id).toString().length > 0) {
                                            page.noteId = modelData.id
                                            if (modelData.type === "Audio")
                                                player.play()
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

pragma ComponentBehavior: Bound
pragma Translator: "MediaNotesPage"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtMultimedia
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: viewer
    objectName: "mediaNoteViewer"

    required property MediaNotes mediaNotes
    required property var favorites
    required property var visibleNotes
    required property var fallbackNotes
    required property bool pageVisible
    property string noteId: ""
    readonly property var viewerNotes: visibleNotes.some(item => item.id === noteId)
        ? visibleNotes : fallbackNotes
    readonly property int viewerIndex: viewerNotes.findIndex(item => item.id === noteId)
    readonly property var note: {
        // Keep the detail view current after a refresh.
        const items = mediaNotes.notes
        return noteId.length ? items.find(item => item.id === noteId) : undefined
    }
    property var attachedFavorites: []

    signal mapRequested(point location)
    signal renameRequested(string id, bool fromViewer)
    signal deleteRequested()
    signal attachRequested()
    signal detachRequested(string mediaId, var favorite)
    signal saveCopyRequested(url source)

    function updateAttachments() {
        attachedFavorites = favorites && note ? mediaNotes.attachedFavorites(noteId) : []
    }
    function stopPlayback() { player.stop() }
    function play() { player.play() }

    onNoteChanged: updateAttachments()
    onFavoritesChanged: updateAttachments()
    Connections {
        target: viewer.favorites ?? null
        function onLocationsChanged() {
            viewer.updateAttachments()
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
                    && source.toString() === viewer.mediaNotes.localUrl(viewer.noteId).toString())
                durationNoteId = viewer.noteId
            else if (mediaStatus === MediaPlayer.LoadingMedia || mediaStatus === MediaPlayer.InvalidMedia
                     || mediaStatus === MediaPlayer.NoMedia)
                durationNoteId = ""
        }
        audioOutput: AudioOutput {}
        videoOutput: videoPreview
        source: viewer.pageVisible && viewer.visible && viewer.note && viewer.note.type !== "Photo"
            ? viewer.mediaNotes.localUrl(viewer.noteId) : ""
    }

    Connections {
        target: viewer
        function onNoteIdChanged() {
            photoZoomAnimation.stop()
            photoViewport.zoom = 1
            photoViewport.panX = 0
            photoViewport.panY = 0
        }
    }

    Kirigami.Heading {
        id: nameDetail
        objectName: "mediaNoteName"
        Layout.fillWidth: true
        level: 2
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        readonly property string detailValue: viewer.note?.title ?? ""
        text: detailValue || qsTr("Note unavailable")
        TapHandler {
            enabled: nameDetail.detailValue.length > 0
            onLongPressed: viewer.mediaNotes.copyDetail(nameDetail.detailValue)
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: viewer.viewerNotes.length > 1 && viewer.viewerIndex >= 0
        QQC.Button {
            objectName: "previousMediaNote"
            text: qsTr("Previous")
            enabled: viewer.viewerIndex > 0
            onClicked: viewer.noteId = viewer.viewerNotes[viewer.viewerIndex - 1].id
        }
        QQC.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("%1 of %2").arg(viewer.viewerIndex + 1).arg(viewer.viewerNotes.length)
        }
        QQC.Button {
            objectName: "nextMediaNote"
            text: qsTr("Next")
            enabled: viewer.viewerIndex + 1 < viewer.viewerNotes.length
            onClicked: viewer.noteId = viewer.viewerNotes[viewer.viewerIndex + 1].id
        }
    }
    QQC.Label {
        objectName: "mediaNoteCreated"
        id: createdDetail
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        readonly property string detailValue: viewer.note
            ? viewer.note.created.toLocaleString(Qt.locale(), Locale.ShortFormat) : ""
        text: detailValue.length ? qsTr("Created: %1").arg(detailValue) : ""
        TapHandler { onLongPressed: viewer.mediaNotes.copyDetail(createdDetail.detailValue) }
    }
    QQC.Label {
        objectName: "mediaNoteDetails"
        id: formatDetail
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        readonly property string detailValue: viewer.note?.format ?? ""
        visible: detailValue.length > 0
        text: visible ? qsTr("Format: %1").arg(detailValue) : ""
        TapHandler { onLongPressed: viewer.mediaNotes.copyDetail(formatDetail.detailValue) }
    }
    QQC.Label {
        id: sizeDetail
        objectName: "mediaNoteSize"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        readonly property string detailValue: viewer.note && viewer.note.size > 0
            ? Qt.locale().formattedDataSize(viewer.note.size) : ""
        visible: detailValue.length > 0
        text: visible ? qsTr("Size: %1").arg(detailValue) : ""
        TapHandler { onLongPressed: viewer.mediaNotes.copyDetail(sizeDetail.detailValue) }
    }
    QQC.Button {
        objectName: "mediaNoteLocation"
        Layout.fillWidth: true
        visible: viewer.note?.hasLocation ?? false
        text: visible ? qsTr("Latitude: %1, Longitude: %2")
            .arg(viewer.note.location.y.toFixed(5)).arg(viewer.note.location.x.toFixed(5)) : ""
        onClicked: viewer.mapRequested(viewer.note.location)
    }

    Item {
        id: photoViewport
        objectName: "mediaPhotoViewport"
        Layout.fillWidth: true
        Layout.preferredHeight: Kirigami.Units.gridUnit * 12
        visible: viewer.note?.type === "Photo"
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
            id: photoZoomAnimation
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
            if (photoZoomAnimation.running) {
                const fraction = (zoom - photoZoomAnimation.startZoom)
                    / (photoZoomAnimation.to - photoZoomAnimation.startZoom)
                panX = photoZoomAnimation.startX + fraction * (photoZoomAnimation.endX - photoZoomAnimation.startX)
                panY = photoZoomAnimation.startY + fraction * (photoZoomAnimation.endY - photoZoomAnimation.startY)
                clampPan()
            }
        }
        onMaxPanXChanged: clampPan()
        onMaxPanYChanged: clampPan()
        Image {
            id: photoPreview
            objectName: "mediaNotePhotoPreview"
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            cache: false
            scale: photoViewport.zoom
            transform: Translate { x: photoViewport.panX; y: photoViewport.panY }
            source: photoViewport.visible ? viewer.mediaNotes.localUrl(viewer.noteId) : ""
        }
        PinchHandler {
            target: null
            enabled: photoPreview.status === Image.Ready
            grabPermissions: PointerHandler.CanTakeOverFromItems | PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
            property real startZoom: 1
            onActiveChanged: if (active) {
                photoZoomAnimation.stop()
                startZoom = photoViewport.zoom
            }
            onUpdated: photoViewport.zoom = Math.max(1, Math.min(3, startZoom * activeScale))
        }
        TapHandler {
            enabled: photoPreview.status === Image.Ready
            onDoubleTapped: function(point) {
                photoZoomAnimation.stop()
                photoZoomAnimation.startZoom = photoViewport.zoom
                photoZoomAnimation.startX = photoViewport.panX
                photoZoomAnimation.startY = photoViewport.panY
                if (photoViewport.zoom !== 1) {
                    photoZoomAnimation.to = 1
                    photoZoomAnimation.endX = 0
                    photoZoomAnimation.endY = 0
                } else {
                    const ratio = 3 / photoViewport.zoom
                    photoZoomAnimation.to = 3
                    photoZoomAnimation.endX = (photoViewport.width / 2 - point.position.x + photoViewport.panX) * ratio
                    photoZoomAnimation.endY = (photoViewport.height / 2 - point.position.y + photoViewport.panY) * ratio
                }
                photoZoomAnimation.start()
            }
        }
        DragHandler {
            target: null
            enabled: photoPreview.status === Image.Ready && photoViewport.zoom > 1
            grabPermissions: PointerHandler.CanTakeOverFromItems | PointerHandler.CanTakeOverFromHandlersOfDifferentType | PointerHandler.ApprovesTakeOverByAnything
            property real startX: 0
            property real startY: 0
            onActiveChanged: if (active) {
                photoZoomAnimation.stop()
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
            ? photoPreview.sourceSize : videoPreview.visible && player.durationNoteId === viewer.noteId
            ? player.metaData.value(MediaMetaData.Resolution) : undefined
        visible: !!resolution && resolution.width > 0 && resolution.height > 0
        readonly property string detailValue: visible
            ? "%1 × %2".arg(resolution.width).arg(resolution.height) : ""
        text: detailValue.length ? qsTr("Resolution: %1").arg(detailValue) : ""
        TapHandler { onLongPressed: viewer.mediaNotes.copyDetail(resolutionDetail.detailValue) }
    }
    VideoOutput {
        id: videoPreview
        objectName: "mediaNoteVideoPreview"
        Layout.fillWidth: true
        Layout.preferredHeight: Kirigami.Units.gridUnit * 12
        fillMode: VideoOutput.PreserveAspectFit
        visible: viewer.note?.type === "Video"
    }
    QQC.Label {
        id: durationDetail
        objectName: "mediaNoteDuration"
        Layout.fillWidth: true
        readonly property var durationValue: viewer.note && viewer.note.type !== "Photo"
            && player.durationNoteId === viewer.noteId
            ? player.metaData.value(MediaMetaData.Duration) : undefined
        readonly property string detailValue: viewer.mediaNotes.formatDuration(durationValue)
        visible: detailValue.length > 0
        text: visible ? qsTr("Duration: %1").arg(detailValue) : ""
        TapHandler {
            onLongPressed: if (durationDetail.visible && durationDetail.detailValue.length > 0)
                viewer.mediaNotes.copyDetail(durationDetail.detailValue)
        }
    }
    QQC.Button {
        objectName: "openMediaNote"
        visible: viewer.note !== undefined
        text: viewer.note?.type !== "Photo"
            ? (player.playbackState === MediaPlayer.PlayingState ? qsTr("Pause") : qsTr("Play"))
            : qsTr("Open file")
        icon.name: viewer.note?.icon ?? ""
        onClicked: {
            if (viewer.note?.type === "Photo")
                viewer.mediaNotes.openFile(viewer.noteId)
            else if (player.playbackState === MediaPlayer.PlayingState)
                player.pause()
            else if (player.source.toString().length > 0)
                player.play()
        }
    }
    QQC.Slider {
        objectName: "mediaNoteSeek"
        Layout.fillWidth: true
        visible: viewer.note !== undefined && viewer.note.type !== "Photo"
        enabled: player.seekable && player.duration > 0
        from: 0
        to: Math.max(1, player.duration)
        value: player.position
        onMoved: player.position = value
        Accessible.name: qsTr("Seek media")
    }
    QQC.Label {
        objectName: "mediaNotePlaybackTime"
        visible: viewer.note !== undefined && viewer.note.type !== "Photo"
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
        visible: viewer.note !== undefined
        text: qsTr("Save a copy…")
        icon.name: "document-save-as"
        onClicked: {
            const source = viewer.mediaNotes.localUrl(viewer.noteId)
            if (source.toString().length)
                viewer.saveCopyRequested(source)
        }
    }
    QQC.Button {
        objectName: "shareMediaNote"
        visible: viewer.note !== undefined
        text: qsTr("Share by email…")
        onClicked: viewer.mediaNotes.shareNotes([viewer.noteId])
    }
    QQC.Button {
        objectName: "attachMediaFavorite"
        visible: viewer.note !== undefined
        text: qsTr("Attach to favorite…")
        enabled: !!viewer.favorites
        onClicked: viewer.attachRequested()
    }
    QQC.Button {
        text: qsTr("Attach to track")
        enabled: false
        visible: viewer.note !== undefined
    }
    QQC.Button {
        objectName: "renameMediaNote"
        visible: viewer.note !== undefined
        text: qsTr("Rename")
        icon.name: "edit-rename"
        onClicked: viewer.renameRequested(viewer.noteId, true)
    }
    QQC.Button {
        objectName: "deleteMediaNote"
        visible: viewer.note !== undefined
        text: qsTr("Delete")
        icon.name: "edit-delete"
        onClicked: viewer.deleteRequested()
    }
    QQC.Button {
        objectName: "showMediaNoteOnMap"
        visible: viewer.note?.hasLocation ?? false
        text: qsTr("Show on map")
        icon.name: "map-globe"
        onClicked: viewer.mapRequested(viewer.note.location)
    }
    Kirigami.Heading {
        Layout.fillWidth: true
        level: 3
        visible: viewer.attachedFavorites.length > 0
        text: qsTr("Attached to")
    }
    Repeater {
        model: viewer.attachedFavorites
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
                onClicked: viewer.mapRequested(attachment.modelData.location)
            }
            QQC.Button {
                objectName: "detachMediaFavorite"
                text: qsTr("Detach")
                Accessible.name: qsTr("Detach from %1").arg(attachment.modelData.name)
                onClicked: viewer.detachRequested(viewer.noteId, attachment.modelData)
            }
        }
    }
    QQC.Button {
        objectName: "showAllMediaNotes"
        text: qsTr("All notes")
        onClicked: viewer.noteId = ""
    }
}

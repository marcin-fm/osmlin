pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "tracksPage"

    required property Tracks tracks
    property bool compactLibrary: false
    property PlaceBackup placeBackup
    property OsmGpxUpload osmGpxUpload
    property ApplicationProfiles profiles
    property MapLocation mapLocation
    property point mapCenter
    property alias folder: browsing.folder
    property alias filtering: browsing.filtering
    property alias trackCriteria: browsing.criteria
    property alias smartFolder: browsing.smartFolder
    property alias organizedGroup: browsing.group
    readonly property bool selecting: selectionWorkflow.selecting
    property alias selection: selectionWorkflow.selection
    readonly property int selectionCount: selectionWorkflow.selectionCount
    readonly property int selectableCount: files.groups.length > 0
        ? files.groups.length : files.count + subfolders.length
    property alias selectionError: selectionWorkflow.selectionError
    readonly property SmartTrackFolders smartFolders: browsing.smartFolders
    readonly property var savedSmartFolders: browsing.savedSmartFolders
    readonly property bool supportedSmartFolder: browsing.supportedSmartFolder
    readonly property var organization: browsing.organization
    readonly property bool libraryRoot: compactLibrary && !folder && !filtering && !selecting
    readonly property bool noTrackRows: files.count === 0 && files.groups.length === 0
        && subfolders.length === 0 && smartFolderNames.length === 0
    readonly property var subfolders: browsing.subfolders
    readonly property var smartFolderNames: !selecting && !filtering && !folder ? savedSmartFolders : []
    readonly property TrackList trackList: browsing.list
    readonly property bool locating: visible && mapLocation !== null && browsing.list.sortMode === Tracks.Nearest
    onLocatingChanged: {
        if (locating)
            mapLocation.startUpdates()
    }

    signal trackChosen(int row, string name)
    signal closeRequested()

    component TrackErrorMessage: Kirigami.InlineMessage {
        type: Kirigami.MessageType.Error
        visible: text.length > 0
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }

    function parentOf(path: string): string {
        return path.substring(0, Math.max(0, path.lastIndexOf("/")))
    }

    function basename(path: string): string {
        return path.substring(path.lastIndexOf("/") + 1)
    }

    TrackActivityDialog {
        id: selectionActivity
        catalog: page.tracks.activityOptions()
        batch: true
        property var pendingFiles: []
        onChosen: activity => {
            const result = selectionWorkflow.applyActivity(pendingFiles, activity)
            if (result.files.length === 0) {
                close()
                selectionWorkflow.finishSelection()
            } else {
                pendingFiles = result.files
                error = result.error
            }
        }
    }

    title: selecting ? qsTr("Selected: %L1").arg(selectionCount)
        : organizedGroup ? organizedGroup.name
        : filtering ? smartFolder || qsTr("Track results") : folder ? basename(folder) : qsTr("Tracks")
    actions: [
        Kirigami.Action {
            objectName: "backFromTracksAction"
            text: page.selecting ? qsTr("Cancel selection")
                : page.organizedGroup ? qsTr("Back to smart folder")
                : page.filtering ? qsTr("Back to tracks")
                : page.folder.length > 0 ? qsTr("Up one folder") : qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: {
                if (page.selecting)
                    selectionWorkflow.finishSelection()
                else if (page.filtering)
                    browsing.closeResults()
                else if (page.folder.length > 0)
                    browsing.upFolder()
                else
                    page.closeRequested()
            }
        },
        Kirigami.Action {
            objectName: "importTrackAction"
            text: qsTr("Import tracks…")
            icon.name: "document-import"
            visible: !page.selecting && !page.filtering
            onTriggered: picker.open()
        },
        Kirigami.Action {
            objectName: "sortTracksAction"
            text: qsTr("Sort by")
            icon.name: "view-sort"
            visible: !page.selecting
            onTriggered: sortDialog.start(false)
        },
        Kirigami.Action {
            objectName: "organizeTracksAction"
            text: qsTr("Organize by")
            icon.name: "view-group"
            visible: !page.selecting && page.smartFolder.length > 0 && page.supportedSmartFolder && !page.organizedGroup
            onTriggered: organizeDialog.start()
        },
        Kirigami.Action {
            objectName: "selectTracksAction"
            text: qsTr("Select")
            icon.name: "edit-select"
            visible: !page.selecting && page.selectableCount > 0
            onTriggered: selectionWorkflow.startSelection()
        }
    ]

    header: TrackErrorMessage {
        objectName: "tracksError"
        text: page.selectionError || page.tracks.error
    }

    TrackFilterDialog {
        id: filterDialog
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
        smartFolders: page.smartFolders
        folders: page.tracks?.folders ?? []
        activityOptions: page.tracks?.activityOptions() ?? []
        filterValues: trackList.filterValues
        onOpened: trackList.requestFilterCities()
        onFiltersRequested: criteria => {
            if (!trackList.checkCriteria(criteria)) {
                error = qsTr("Check the track filter ranges and dates.")
                return
            }
            browsing.showResults(criteria, "")
            close()
        }
        onFolderSaved: name => browsing.showResults(page.smartFolders.criteria(name), name)
    }

    TrackVisibilityDialog {
        id: visibilityDialog
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
        tracks: page.tracks
    }

    TrackOrganizationDialog {
        id: organizeDialog
        smartFolders: page.smartFolders
        smartFolder: page.smartFolder
        organization: page.organization
        organizationOptions: trackList.organizationOptions
        pageWidth: page.width
        onOrganizationSaved: browsing.organizationSaved()
    }

    QQC.Dialog {
        id: removeSmartFolder
        title: qsTr("Delete smart folder?")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("The tracks in this folder will stay in your library.")
            }
            TrackErrorMessage {
                objectName: "deleteSmartTrackFolderError"
                Layout.fillWidth: true
                text: page.smartFolders?.error ?? ""
            }
            QQC.Button {
                Layout.alignment: Qt.AlignRight
                objectName: "confirmDeleteSmartTrackFolder"
                text: qsTr("Delete")
                onClicked: {
                    if (browsing.deleteSmartFolder()) {
                        removeSmartFolder.close()
                    }
                }
            }
        }
    }

    FileDialog {
        id: picker
        objectName: "importTrackPicker"
        title: qsTr("Import track")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Track files (*.gpx *.GPX *.kml *.KML *.kmz *.KMZ)")]
        onAccepted: {
            const failed = []
            for (const file of selectedFiles) {
                if (!page.tracks.importGpx(file, page.folder))
                    failed.push(page.tracks.error)
            }
            if (failed.length > 0)
                page.Kirigami.ApplicationWindow.window.showPassiveNotification(failed[0])
        }
    }

    QQC.Dialog {
        id: folderNameDialog
        objectName: "trackFolderNameDialog"
        property bool renaming: false

        function start(rename: bool) {
            renaming = rename
            folderName.text = rename ? page.basename(page.folder) : ""
            open()
            folderName.forceActiveFocus()
            folderName.selectAll()
        }

        title: renaming ? qsTr("Rename folder") : qsTr("New folder")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.TextField {
                id: folderName
                objectName: "trackFolderName"
                Layout.fillWidth: true
                placeholderText: qsTr("Folder name")
                Accessible.name: placeholderText
                onAccepted: saveFolder.clicked()
            }
            TrackErrorMessage {
                objectName: "trackFolderError"
                Layout.fillWidth: true
                text: page.tracks.error
            }
            QQC.Button {
                id: saveFolder
                objectName: "saveTrackFolder"
                Layout.alignment: Qt.AlignRight
                text: folderNameDialog.renaming ? qsTr("Rename") : qsTr("Create")
                onClicked: {
                    const name = folderName.text.trim()
                    if (folderNameDialog.renaming) {
                        if (!page.tracks.renameFolder(page.folder, name))
                            return
                        const parentFolder = page.parentOf(page.folder)
                        page.folder = parentFolder ? parentFolder + "/" + name : name
                    } else if (!page.tracks.createFolder(page.folder, name)) {
                        return
                    }
                    folderNameDialog.close()
                }
            }
        }
    }

    TrackFolderMoveDialog {
        id: folderPicker
        tracks: page.tracks
        pageWidth: page.width
        folder: page.folder
        selectedTracks: page.selection?.tracks ?? []
        selectedFolders: page.selection?.folders ?? []
        selectedGroups: page.selection?.groups ?? []
        onSelectionMoveRequested: folderPicker.startMove(
            trackList.filesInGroups(page.selection?.groups ?? []))
        onFolderMoved: newPath => page.folder = newPath
        onSelectionMoveFinished: (remainingTracks, remainingFolders, remainingGroups, error) =>
            selectionWorkflow.keepFailedOperations(remainingTracks, remainingFolders, remainingGroups, error)
        onListRefreshRequested: {
            if (!page.filtering)
                Qt.callLater(files.positionViewAtBeginning)
        }
    }

    QQC.Dialog {
        id: deleteFolderDialog
        objectName: "deleteTrackFolderDialog"
        title: qsTr("Delete folder?")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: qsTr("Delete %1 and its contents, including %n saved track(s)?", "",
                           page.tracks?.countInFolder(page.folder) ?? 0).arg(page.basename(page.folder))
            }
            TrackErrorMessage {
                objectName: "deleteTrackFolderError"
                Layout.fillWidth: true
                text: page.tracks.error
            }
            QQC.Button {
                objectName: "confirmTrackFolderDelete"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Delete")
                onClicked: {
                    if (page.tracks.removeFolder(page.folder)) {
                        page.folder = page.parentOf(page.folder)
                        deleteFolderDialog.close()
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: selectionMenu
        objectName: "selectedTracksMenu"
        title: qsTr("Selected tracks")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.ItemDelegate {
                objectName: "exportSelectedTracks"
                Layout.fillWidth: true
                text: qsTr("Export…")
                enabled: page.placeBackup !== null
                onClicked: {
                    selectionMenu.close()
                    selectionWorkflow.exportFiles(selectionWorkflow.selectedFiles(), true, exportSelection)
                }
            }
            QQC.ItemDelegate {
                objectName: "uploadSelectedTracksToOsm"
                Layout.fillWidth: true
                text: qsTr("Upload to OpenStreetMap…")
                visible: page.osmGpxUpload?.account.available ?? false
                onClicked: {
                    selectionMenu.close()
                    const selected = selectionWorkflow.selectedFiles()
                    if (selected.length > 0)
                        uploadSelection.choose(selected)
                    else
                        page.selectionError = qsTr("There are no tracks in the selection.")
                }
            }
            QQC.ItemDelegate {
                objectName: "moveSelectedTracks"
                Layout.fillWidth: true
                text: qsTr("Move…")
                visible: (page.selection?.groups.length ?? 0) === 0
                onClicked: {
                    selectionMenu.close()
                    folderPicker.pick("", true)
                }
            }
            QQC.ItemDelegate {
                objectName: "setSelectedTrackAppearance"
                Layout.fillWidth: true
                text: qsTr("Change appearance…")
                onClicked: {
                    selectionMenu.close()
                    const selected = selectionWorkflow.selectedFiles()
                    if (selected.length > 0) {
                        batchAppearance.start(selected)
                    } else {
                        page.selectionError = qsTr("There are no tracks in the selection.")
                    }
                }
            }
            QQC.ItemDelegate {
                objectName: "setSelectedTrackActivity"
                Layout.fillWidth: true
                text: qsTr("Set activity…")
                onClicked: {
                    selectionMenu.close()
                    const selected = selectionWorkflow.selectedFiles()
                    if (selected.length > 0) {
                        selectionActivity.pendingFiles = selected
                        selectionActivity.open()
                    } else {
                        page.selectionError = qsTr("There are no tracks in the selection.")
                    }
                }
            }
            QQC.ItemDelegate {
                objectName: "deleteSelectedTracks"
                Layout.fillWidth: true
                text: qsTr("Delete…")
                onClicked: {
                    selectionMenu.close()
                    deleteSelectionDialog.open()
                }
            }
        }
    }

    BatchTrackAppearanceDialog {
        id: batchAppearance
        tracks: page.tracks
        pageWidth: page.width
        pageHeight: page.height
        onChangesSaved: selectionWorkflow.finishSelection()
    }

    OsmGpxUploadDialog {
        id: uploadSelection
        uploader: page.osmGpxUpload
    }

    QQC.Dialog {
        id: deleteSelectionDialog
        objectName: "deleteSelectedTracksDialog"
        title: qsTr("Delete selected items?")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.Label {
                objectName: "deleteSelectedTracksConfirmationText"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("You are about to delete %1 item(s). Continue?").arg(page.selectionCount)
            }
            QQC.Button {
                objectName: "confirmDeleteSelectedTracks"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Delete")
                onClicked: {
                    deleteSelectionDialog.close()
                    selectionWorkflow.deleteSelection()
                }
            }
        }
    }

    FileDialog {
        id: exportPicker
        objectName: "exportTrackPicker"
        property string sourceFile

        title: qsTr("Export track")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "gpx"
        nameFilters: [qsTr("GPX files (*.gpx)")]
        onAccepted: page.tracks.exportGpx(sourceFile, selectedFile)
    }

    FileDialog {
        id: exportSelection
        objectName: "exportSelectedTracksPicker"
        property var sourceFiles: []
        property var selectionSnapshot: null
        title: qsTr("Export selected tracks")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "osf"
        nameFilters: [qsTr("OsmAnd backup files (*.osf)")]
        onAccepted: selectionWorkflow.exportAccepted(() => page.placeBackup, exportSelection)
    }

    TrackSortDialog {
        id: sortDialog
        sortList: trackList
        tracks: page.tracks
        folder: page.folder
    }

    TrackSelectionWorkflow {
        id: selectionWorkflow
        tracks: page.tracks
        trackList: page.trackList
        groups: files.groups
        subfolders: page.subfolders
        selectableCount: page.selectableCount

    }

    TrackBrowsingState {
        id: browsing
        tracks: page.tracks
        mapLocation: page.mapLocation
        mapCenter: page.mapCenter
        onScrollToStart: files.positionViewAtBeginning()
    }

    ListView {
        id: files
        objectName: "trackFiles"
        readonly property var groups: trackList.groups
        model: groups.length > 0 ? null : trackList
        clip: true

        header: Column {
            width: files.width

            QQC.ItemDelegate {
                id: sortRow
                objectName: "sortTracksRow"
                width: parent.width
                visible: page.libraryRoot
                implicitHeight: 60
                leftPadding: Kirigami.Units.largeSpacing
                icon.name: trackList.sortMode === Tracks.LastModified ? "document-open-recent" : "view-sort"
                text: qsTr("Sort by")
                readonly property string currentSort: trackList.sortOptions.find(
                    option => option.mode === trackList.sortMode)?.label ?? ""
                Accessible.description: currentSort
                onClicked: sortDialog.start(false)

                contentItem: RowLayout {
                    spacing: Kirigami.Units.largeSpacing
                    Kirigami.Icon {
                        source: sortRow.icon.name
                        Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                        Layout.preferredHeight: width
                        Accessible.ignored: true
                    }
                    ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing
                        QQC.Label { text: sortRow.text }
                        QQC.Label {
                            Layout.fillWidth: true
                            text: sortRow.currentSort
                            elide: Text.ElideRight
                            opacity: 0.75
                        }
                    }
                }
            }
            Kirigami.Separator {
                width: parent.width
                visible: page.libraryRoot
            }
            RowLayout {
                width: parent.width
                visible: page.selecting
                QQC.CheckBox {
                    objectName: "selectAllTracks"
                    text: qsTr("Select all")
                    enabled: page.selectableCount > 0
                    checked: enabled && page.selectionCount === page.selectableCount
                    nextCheckState: () => checkState
                    onClicked: selectionWorkflow.toggleAll()
                }
                Item { Layout.fillWidth: true }
                QQC.ToolButton {
                    objectName: "showSelectedTracks"
                    text: qsTr("Show on map")
                    enabled: page.selectionCount > 0
                    onClicked: {
                        const selected = selectionWorkflow.selectedFiles()
                        if (selected.length === 0)
                            page.selectionError = qsTr("There are no tracks in the selection.")
                        else if (page.tracks.showFiles(selected))
                            selectionWorkflow.finishSelection()
                    }
                }
                QQC.ToolButton {
                    objectName: "selectedTracksOptions"
                    text: qsTr("More")
                    enabled: page.selectionCount > 0
                    onClicked: selectionMenu.open()
                }
            }
            RowLayout {
                width: parent.width
                visible: !page.selecting
                QQC.Label {
                    Layout.fillWidth: true
                    visible: !page.libraryRoot
                    text: files.groups.length > 0 ? qsTr("%L1 groups").arg(files.groups.length)
                        : page.filtering ? qsTr("%L1 results").arg(files.count)
                        : page.folder ? qsTr("Tracks / %1").arg(page.folder) : qsTr("Tracks")
                    textFormat: Text.PlainText
                    leftPadding: Kirigami.Units.largeSpacing
                    elide: Text.ElideLeft
                }
                QQC.ToolButton {
                    objectName: "filterTracks"
                    visible: page.supportedSmartFolder && !page.organizedGroup
                    text: page.filtering ? qsTr("Edit filters") : qsTr("Filter tracks")
                    onClicked: filterDialog.start(
                        page.filtering ? page.trackCriteria : page.folder ? { folder: page.folder } : {},
                        page.smartFolder)
                }
                QQC.ToolButton {
                    objectName: "closeTrackResults"
                    visible: page.filtering
                    text: qsTr("Back")
                    onClicked: browsing.closeResults()
                }
                QQC.ToolButton {
                    objectName: "deleteSmartTrackFolder"
                    visible: page.smartFolder.length > 0 && !page.organizedGroup
                    text: qsTr("Delete…")
                    onClicked: removeSmartFolder.open()
                }
                QQC.ToolButton {
                    objectName: "showFilteredTracks"
                    visible: page.filtering && page.supportedSmartFolder
                    enabled: files.count > 0 || files.groups.length > 0
                    text: qsTr("Show on map")
                    onClicked: visibilityDialog.start(page.organizedGroup?.name || page.smartFolder
                        || qsTr("Track results"), page.trackCriteria,
                        page.organization, page.organizedGroup?.key ?? "")
                }
                QQC.ToolButton {
                    objectName: "manageTrackFolders"
                    visible: !page.filtering
                    text: qsTr("Folders")
                    icon.name: "folder"
                    onClicked: folderMenu.open()

                    QQC.Menu {
                        id: folderMenu
                        objectName: "trackFolderMenu"
                        y: parent.height
                        QQC.MenuItem {
                            objectName: "newTrackFolderAction"
                            text: qsTr("New folder")
                            onTriggered: folderNameDialog.start(false)
                        }
                        QQC.MenuItem {
                            objectName: "sortTrackSubfoldersAction"
                            text: qsTr("Sort subfolders")
                            visible: page.subfolders.length > 0
                            height: visible ? implicitHeight : 0
                            onTriggered: sortDialog.start(true)
                        }
                        QQC.MenuItem {
                            objectName: "renameTrackFolderAction"
                            text: qsTr("Rename folder")
                            enabled: page.folder.length > 0
                            onTriggered: folderNameDialog.start(true)
                        }
                        QQC.MenuItem {
                            objectName: "moveTrackFolderAction"
                            text: qsTr("Move folder")
                            enabled: page.folder.length > 0
                            onTriggered: folderPicker.pick("")
                        }
                        QQC.MenuItem {
                            objectName: "exportTrackFolderAction"
                            text: qsTr("Export folder…")
                            enabled: page.folder.length > 0 && page.placeBackup !== null
                            onTriggered: selectionWorkflow.exportFiles(page.tracks.filesInFolders([page.folder]), false, exportSelection)
                        }
                        QQC.MenuItem {
                            objectName: "deleteTrackFolderAction"
                            text: qsTr("Delete folder")
                            enabled: page.folder.length > 0
                            onTriggered: deleteFolderDialog.open()
                        }
                        QQC.MenuItem {
                            objectName: "showTrackFolderOnMap"
                            text: qsTr("Show tracks on map")
                            enabled: page.folder.length > 0 && page.tracks.countInFolder(page.folder) > 0
                            onTriggered: visibilityDialog.start(page.basename(page.folder), { folder: page.folder })
                        }
                    }
                }
            }
            QQC.ItemDelegate {
                objectName: "tracksOnMap"
                visible: !page.selecting && !page.filtering && !page.folder
                height: visible ? implicitHeight : 0
                width: files.width
                icon.name: "layer-visible-on"
                text: qsTr("On map (%L1)").arg(page.tracks.shownFiles.length)
                onClicked: visibilityDialog.start("", {})
            }
            Repeater {
                model: page.smartFolderNames
                QQC.ItemDelegate {
                    required property string modelData
                    objectName: "smartTrackFolder-" + modelData
                    width: files.width
                    icon.name: "folder-saved-search"
                    text: qsTr("Smart folder: %1").arg(modelData)
                    onClicked: browsing.showResults(page.smartFolders.criteria(modelData), modelData)
                }
            }
            Repeater {
                model: page.subfolders
                QQC.ItemDelegate {
                    id: folderEntry
                    required property string modelData
                    objectName: "trackFolder-" + modelData
                    width: files.width
                    icon.name: "folder"
                    text: page.basename(modelData)
                    rightPadding: page.selecting ? folderCheck.width + Kirigami.Units.largeSpacing : leftPadding
                    onPressAndHold: {
                        if (!page.selecting)
                            selectionWorkflow.modifySelection("folders", modelData, true)
                    }
                    onClicked: {
                        if (page.selecting) {
                            selectionWorkflow.modifySelection("folders", modelData, false)
                        } else {
                            browsing.openFolder(modelData)
                        }
                    }
                    QQC.CheckBox {
                        id: folderCheck
                        objectName: "selectTrackFolder-" + folderEntry.modelData
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.selecting
                        Accessible.name: qsTr("Folder: %1").arg(folderEntry.text)
                        checked: page.selection?.folders.includes(folderEntry.modelData) ?? false
                        nextCheckState: () => checkState
                        onClicked: selectionWorkflow.modifySelection("folders", folderEntry.modelData, false)
                    }
                }
            }
        }

        footer: Column {
            width: files.width

            Loader {
                width: files.width
                active: page.libraryRoot && page.noTrackRows
                sourceComponent: Item {
                    implicitHeight: emptyTracks.implicitHeight
                    PlaceLibraryEmptyState {
                        id: emptyTracks
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.margins: Kirigami.Units.largeSpacing * 2
                        title: qsTr("You don't have track files.")
                        description: qsTr("You can import, create, or record track files using osmlin.")
                        onImportRequested: picker.open()
                    }
                }
            }

            Repeater {
                model: files.groups
                QQC.ItemDelegate {
                    id: groupEntry
                    required property var modelData
                    objectName: "organizedTrackGroup-" + modelData.key
                    width: files.width
                    icon.name: "folder"
                    text: qsTr("%1 (%L2)").arg(modelData.name).arg(modelData.count)
                    rightPadding: page.selecting ? groupCheck.width + Kirigami.Units.largeSpacing : leftPadding
                    onPressAndHold: {
                        if (!page.selecting)
                            selectionWorkflow.modifySelection("groups", modelData.key, true)
                    }
                    onClicked: {
                        if (page.selecting) {
                            selectionWorkflow.modifySelection("groups", modelData.key, false)
                        } else {
                            browsing.openGroup(modelData)
                        }
                    }
                    QQC.CheckBox {
                        id: groupCheck
                        objectName: "selectOrganizedTrackGroup-" + groupEntry.modelData.key
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.selecting
                        Accessible.name: qsTr("Group: %1").arg(groupEntry.text)
                        checked: page.selection?.groups.includes(groupEntry.modelData.key) ?? false
                        nextCheckState: () => checkState
                        onClicked: selectionWorkflow.modifySelection("groups", groupEntry.modelData.key, false)
                    }
                }
            }

            QQC.Label {
                objectName: "trackFolderStatistics"
                readonly property var statistics: trackList.statistics
                readonly property int distanceUnit: page.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters
                readonly property int altitudeUnit: page.profiles?.altitudeUnit ?? UnitFormatter.Meters
                width: files.width
                visible: !page.selecting && (statistics.count ?? 0) > 0
                padding: Kirigami.Units.largeSpacing
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                text: visible ? qsTr("Tracks: %L1 · Distance: %2 · Uphill: %3 · Downhill: %4 · Duration: %5 · Size: %6")
                    .arg(statistics.count)
                    .arg(UnitFormatter.distance(statistics.distance, distanceUnit))
                    .arg(UnitFormatter.altitude(statistics.uphill, altitudeUnit))
                    .arg(UnitFormatter.altitude(statistics.downhill, altitudeUnit))
                    .arg(UnitFormatter.digitalDuration(statistics.duration))
                    .arg(UnitFormatter.dataSize(statistics.fileSize)) : ""
            }
        }

        delegate: QQC.ItemDelegate {
            id: entry
            required property string name
            required property string fileName
            required property bool shown
            objectName: "trackEntry"

            width: ListView.view.width
            text: name
            rightPadding: (page.selecting ? trackCheck.width
                : visibilitySwitch.width + exportButton.width + moveButton.width) + Kirigami.Units.largeSpacing
            onPressAndHold: {
                if (!page.selecting)
                    selectionWorkflow.modifySelection("tracks", fileName, true)
            }
            onClicked: {
                if (page.selecting) {
                    selectionWorkflow.modifySelection("tracks", fileName, false)
                    return
                }
                const row = page.tracks.rowForFile(fileName)
                if (row >= 0)
                    page.trackChosen(row, name)
            }

            QQC.CheckBox {
                id: trackCheck
                objectName: "selectTrack-" + entry.fileName
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: page.selecting
                Accessible.name: qsTr("Track: %1").arg(entry.name)
                checked: page.selection?.tracks.includes(entry.fileName) ?? false
                nextCheckState: () => checkState
                onClicked: selectionWorkflow.modifySelection("tracks", entry.fileName, false)
            }

            QQC.Switch {
                id: visibilitySwitch
                objectName: "trackShown"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: !page.selecting
                Accessible.name: qsTr("Show %1 on map").arg(entry.name)
                checked: entry.shown
                onToggled: {
                    if (!page.tracks.setShown(page.tracks.rowForFile(entry.fileName), checked))
                        checked = Qt.binding(() => entry.shown)
                }
            }

            QQC.ToolButton {
                id: exportButton
                objectName: "exportTrack"
                anchors.right: visibilitySwitch.left
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Export…")
                visible: !page.selecting
                Accessible.name: qsTr("Export %1").arg(entry.name)
                onClicked: {
                    exportPicker.sourceFile = entry.fileName
                    exportPicker.open()
                }
            }
            QQC.ToolButton {
                id: moveButton
                objectName: "moveTrackToFolder"
                visible: !page.selecting && (page.tracks?.folders.length ?? 0) > 0
                width: visible ? implicitWidth : 0
                anchors.right: exportButton.left
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "folder-move"
                text: qsTr("Move")
                Accessible.name: qsTr("Move %1").arg(entry.name)
                onClicked: folderPicker.pick(entry.fileName)
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, implicitWidth)
            visible: page.noTrackRows && !page.libraryRoot
            text: !page.supportedSmartFolder ? qsTr("Unsupported Android filters")
                : page.filtering ? qsTr("No matching tracks") : qsTr("No tracks")
            explanation: !page.supportedSmartFolder
                ? qsTr("osmlin can back up this folder for OsmAnd, but cannot apply its filters here.")
                : page.filtering ? qsTr("Change the filters to search again.")
                : qsTr("Import a GPX file to show its track on the map.")
        }

    }
}

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import QtPositioning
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
    property string folder: ""
    property bool filtering: false
    property var trackCriteria: ({})
    property string smartFolder: ""
    property var organizedGroup: null
    readonly property bool selecting: selection !== null
    property var selection: null
    readonly property int selectionCount: selecting
        ? selection.tracks.length + selection.folders.length + selection.groups.length : 0
    readonly property int selectableCount: files.groups.length > 0
        ? files.groups.length : files.count + subfolders.length
    property string selectionError: ""
    readonly property SmartTrackFolders smartFolders: tracks?.smartFolders ?? null
    readonly property var savedSmartFolders: smartFolders?.names ?? []
    readonly property bool supportedSmartFolder: !smartFolder
        || (savedSmartFolders.includes(smartFolder) && smartFolders.isSupported(smartFolder))
    property var organization: ({})
    readonly property bool libraryRoot: compactLibrary && !folder && !filtering && !selecting
    readonly property bool noTrackRows: files.count === 0 && files.groups.length === 0
        && subfolders.length === 0 && smartFolderNames.length === 0
    readonly property var subfolders: filtering ? []
        : (tracks?.folders ?? []).filter(path => page.parentOf(path) === folder)
    readonly property var smartFolderNames: !selecting && !filtering && !folder ? savedSmartFolders : []
    readonly property bool locating: visible && mapLocation !== null && trackList.sortMode === Tracks.Nearest
    onLocatingChanged: {
        if (locating)
            mapLocation.startUpdates()
    }

    signal trackChosen(int row, string name)
    signal closeRequested()

    function updateOrganization() {
        organization = smartFolder ? smartFolders?.organization(smartFolder) ?? {} : {}
    }

    onSmartFolderChanged: updateOrganization()
    onSmartFoldersChanged: updateOrganization()
    Connections {
        target: page.smartFolders
        function onChanged() { page.updateOrganization() }
    }

    function parentOf(path: string): string {
        return path.substring(0, Math.max(0, path.lastIndexOf("/")))
    }

    function basename(path: string): string {
        return path.substring(path.lastIndexOf("/") + 1)
    }

    function startSelection() {
        selectionError = ""
        selection = { tracks: [], folders: [], groups: [] }
    }

    function modifySelection(kind: string, key: string, allowStart: bool) {
        if (!selecting) {
            if (!allowStart)
                return
            startSelection()
        }
        selectionError = ""
        const next = Object.assign({}, selection)
        const current = next[kind]
        next[kind] = current.includes(key) ? current.filter(item => item !== key) : current.concat(key)
        selection = next
    }

    function selectedFiles(): var {
        const selected = selection
        return selected.tracks.concat(tracks.filesInFolders(selected.folders),
                                      trackList.filesInGroups(selected.groups))
    }

    function exportFiles(files: var, fromSelection: bool) {
        selectionError = ""
        if (files.length === 0) {
            selectionError = qsTr("There are no tracks in the selection.")
            return
        }
        exportSelection.sourceFiles = files.slice()
        exportSelection.selectionSnapshot = fromSelection ? selection : null
        exportSelection.open()
    }

    function toggleAll() {
        if (selectionCount === selectableCount) {
            startSelection()
        } else {
            selectionError = ""
            selection = files.groups.length > 0
                ? { tracks: [], folders: [], groups: files.groups.map(group => group.key) }
                : { tracks: trackList.fileNames(), folders: subfolders, groups: [] }
        }
    }

    function finishSelection() {
        selectionError = ""
        selection = null
    }

    function keepFailedOperations(remainingTracks: var, remainingFolders: var, remainingGroups: var, error: string) {
        if (remainingTracks.length === 0 && remainingFolders.length === 0 && remainingGroups.length === 0) {
            finishSelection()
        } else {
            selection = { tracks: remainingTracks, folders: remainingFolders, groups: remainingGroups }
            selectionError = error
        }
    }

    function deleteSelection() {
        const selected = selection
        const selectedTracks = new Set(selected.tracks.concat(trackList.filesInGroups(selected.groups)))
        const failedFolders = []
        const failedFiles = []
        let error = ""
        for (const folder of selected.folders) {
            if (!tracks.removeFolder(folder) && tracks.folders.includes(folder)) {
                failedFolders.push(folder)
                error = tracks.error
            }
        }
        for (const file of selectedTracks) {
            if (selected.folders.some(folder => file.startsWith(folder + "/")) && tracks.rowForFile(file) < 0)
                continue
            if (!tracks.removeTrackFile(file)) {
                failedFiles.push(file)
                error = tracks.error
            }
        }
        const failedGroups = selected.groups.filter(group => trackList.filesInGroups([group])
            .some(file => failedFiles.includes(file)))
        const groupedFiles = trackList.filesInGroups(failedGroups)
        keepFailedOperations(failedFiles.filter(file => !groupedFiles.includes(file)),
                             failedFolders, failedGroups, error)
    }

    TrackActivityDialog {
        id: selectionActivity
        catalog: page.tracks.activityOptions()
        batch: true
        property var pendingFiles: []
        onChosen: activity => {
            const failed = []
            let failure = ""
            for (const file of pendingFiles) {
                if (!page.tracks.setActivity(file, activity)) {
                    failed.push(file)
                    failure = page.tracks.error
                }
            }
            if (failed.length === 0) {
                close()
                page.finishSelection()
            } else {
                pendingFiles = failed
                error = failure
            }
        }
    }

    function showResults(criteria: var, name: string) {
        organizedGroup = null
        trackCriteria = criteria
        smartFolder = name
        filtering = true
        files.positionViewAtBeginning()
    }

    function closeResults() {
        if (organizedGroup) {
            organizedGroup = null
            files.positionViewAtBeginning()
            return
        }
        filtering = false
        smartFolder = ""
        trackCriteria = ({})
        files.positionViewAtBeginning()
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
                    page.finishSelection()
                else if (page.filtering)
                    page.closeResults()
                else if (page.folder.length > 0)
                    page.folder = page.parentOf(page.folder)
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
            onTriggered: page.startSelection()
        }
    ]

    header: Kirigami.InlineMessage {
        objectName: "tracksError"
        visible: text.length > 0
        text: page.selectionError || page.tracks.error
        type: Kirigami.MessageType.Error
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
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
            page.showResults(criteria, "")
            close()
        }
        onFolderSaved: name => page.showResults(page.smartFolders.criteria(name), name)
    }

    TrackVisibilityDialog {
        id: visibilityDialog
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
        tracks: page.tracks
    }

    QQC.Dialog {
        id: organizeDialog
        objectName: "organizeTrackFolderDialog"
        title: qsTr("Organize by")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        readonly property var organizationOptions: trackList.organizationOptions
        readonly property var option: organizationOptions[Math.max(0, organizeType.currentIndex)]

        function setStep(useSaved: bool) {
            const value = useSaved ? page.organization.stepSize * option.scale : option.size
            groupStep.text = option.scale && Number.isFinite(value)
                ? value.toLocaleString(Qt.locale(), "g", 12)
                : ""
        }

        function start() {
            const index = organizationOptions.findIndex(item => item.type === page.organization.type)
            organizeType.currentIndex = Math.max(0, index)
            setStep(index > 0)
            open()
        }

        contentItem: ColumnLayout {
            QQC.ComboBox {
                id: organizeType
                objectName: "trackOrganizationType"
                Layout.fillWidth: true
                Accessible.name: qsTr("Group tracks by")
                model: organizeDialog.organizationOptions
                textRole: "label"
                onActivated: organizeDialog.setStep(false)
            }
            QQC.TextField {
                id: groupStep
                objectName: "trackOrganizationStep"
                Layout.fillWidth: true
                visible: organizeDialog.option.scale > 0
                placeholderText: qsTr("Group size (%1)").arg(organizeDialog.option.unit ?? "")
                Accessible.name: placeholderText
                inputMethodHints: Qt.ImhFormattedNumbersOnly
            }
            Kirigami.InlineMessage {
                objectName: "trackOrganizationError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: page.smartFolders?.error ?? ""
                visible: text.length > 0
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "saveTrackOrganization"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Apply")
                onClicked: {
                    let step = 0
                    if (organizeDialog.option.scale) {
                        try {
                            step = Number.fromLocaleString(Qt.locale(), groupStep.text)
                                / organizeDialog.option.scale
                        } catch (exception) {
                            step = 0
                        }
                    }
                    if (page.smartFolders.setOrganization(page.smartFolder, organizeDialog.option.type, step)) {
                        organizeDialog.close()
                        files.positionViewAtBeginning()
                    }
                }
            }
        }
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
            Kirigami.InlineMessage {
                objectName: "deleteSmartTrackFolderError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: page.smartFolders?.error ?? ""
                visible: text.length > 0
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                Layout.alignment: Qt.AlignRight
                objectName: "confirmDeleteSmartTrackFolder"
                text: qsTr("Delete")
                onClicked: {
                    if (page.smartFolders.remove(page.smartFolder)) {
                        page.closeResults()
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
            Kirigami.InlineMessage {
                objectName: "trackFolderError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: page.tracks.error
                visible: text.length > 0
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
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

    QQC.Dialog {
        id: folderPicker
        objectName: "trackFolderPicker"
        property string sourceFile: ""
        property bool movingSelection: false
        property var pendingConflicts: []
        property var failedTracks: []
        property var failedFolders: []
        property var plannedFiles: []
        property var resolutions: ({})
        property string moveError: ""
        property string destination: ""
        readonly property string conflictingFile: pendingConflicts[0] ?? ""
        readonly property var sourceFolders: movingSelection ? page.selection?.folders ?? []
            : sourceFile ? [] : [page.folder]

        function pick(file, multiple = false) {
            sourceFile = file
            movingSelection = multiple
            pendingConflicts = []
            failedTracks = []
            failedFolders = []
            plannedFiles = []
            resolutions = ({})
            moveError = ""
            destinations.currentIndex = 0
            open()
        }

        function startMove() {
            destination = destinations.currentValue
            moveError = ""
            if (movingSelection) {
                moveFiles(page.selection.tracks.concat(trackList.filesInGroups(page.selection.groups)))
            } else if (sourceFile) {
                moveFiles([sourceFile])
            } else {
                const name = page.basename(page.folder)
                if (!page.tracks.moveFolder(page.folder, destination)) {
                    moveError = page.tracks.error
                    return
                }
                page.folder = destination ? destination + "/" + name : name
                close()
            }
        }

        function moveFiles(filesToMove: var) {
            const pending = []
            const unique = [...new Set(filesToMove)].filter(file =>
                !sourceFolders.some(folder => file.startsWith(folder + "/")))
            const names = new Set()
            for (const file of unique) {
                if (page.tracks.rowForFile(file) < 0) {
                    moveError = qsTr("A selected track is no longer available.")
                    return
                }
                const name = page.basename(file)
                if (names.has(name)) {
                    moveError = qsTr("Selected tracks have the same file name: %1").arg(name)
                    return
                }
                names.add(name)
                if (page.tracks.hasMoveConflict(file, destination))
                    pending.push(file)
            }
            for (const folder of sourceFolders) {
                const target = destination ? destination + "/" + page.basename(folder) : page.basename(folder)
                if (destination === folder || destination.startsWith(folder + "/")
                        || (target !== folder && page.tracks.folders.includes(target))) {
                    moveError = qsTr("A selected folder cannot be moved to that destination.")
                    return
                }
            }
            plannedFiles = unique
            pendingConflicts = pending
            if (!conflictingFile)
                executeMove()
        }

        function resolveConflict(resolution: int) {
            const file = conflictingFile
            if (resolution === Tracks.RefuseConflict) {
                close()
                return
            }
            const choices = Object.assign({}, resolutions)
            choices[file] = resolution
            resolutions = choices
            pendingConflicts = pendingConflicts.slice(1)
            if (!conflictingFile)
                executeMove()
        }

        function executeMove() {
            const failed = []
            const failedDirs = []
            for (const folder of sourceFolders) {
                if (!page.tracks.moveFolder(folder, destination)) {
                    failedDirs.push(folder)
                    moveError = page.tracks.error
                }
            }
            for (const file of plannedFiles) {
                if (!page.tracks.moveTrack(file, destination, resolutions[file] ?? Tracks.RefuseConflict)) {
                    failed.push(file)
                    moveError = page.tracks.error
                }
            }
            failedTracks = failed
            failedFolders = failedDirs
            finishMove()
        }

        function finishMove() {
            if (movingSelection) {
                page.keepFailedOperations(failedTracks, failedFolders, [], moveError)
            } else if (failedTracks.length > 0) {
                return
            }
            close()
            if (!page.filtering)
                Qt.callLater(files.positionViewAtBeginning)
        }

        title: conflictingFile ? qsTr("Track already exists")
            : movingSelection ? qsTr("Move selected items") : sourceFile ? qsTr("Move track") : qsTr("Move folder")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        modal: true
        closePolicy: conflictingFile ? QQC.Popup.NoAutoClose : QQC.Popup.CloseOnEscape
        standardButtons: conflictingFile ? QQC.Dialog.NoButton : QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.ComboBox {
                id: destinations
                objectName: "trackFolderDestination"
                Layout.fillWidth: true
                visible: !folderPicker.conflictingFile
                Accessible.name: qsTr("Destination")
                textRole: "label"
                valueRole: "path"
                model: [{ path: "", label: qsTr("Tracks") }].concat((page.tracks?.folders ?? [])
                    .filter(path => !folderPicker.sourceFolders.some(source => path === source || path.startsWith(source + "/")))
                    .map(path => ({ path: path, label: path })))
            }
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                visible: !!folderPicker.conflictingFile
                text: qsTr("%1 already exists in the destination. Replace it or keep both files?")
                    .arg(page.basename(folderPicker.conflictingFile))
            }
            Kirigami.InlineMessage {
                objectName: "trackFolderMoveError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: folderPicker.moveError
                visible: text.length > 0
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "confirmTrackFolderMove"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Move")
                visible: !folderPicker.conflictingFile
                onClicked: folderPicker.startMove()
            }
            Flow {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing
                visible: !!folderPicker.conflictingFile
                QQC.Button {
                    text: qsTr("Skip")
                    onClicked: folderPicker.resolveConflict(Tracks.RefuseConflict)
                }
                QQC.Button {
                    objectName: "duplicateTrackMove"
                    text: qsTr("Keep both")
                    onClicked: folderPicker.resolveConflict(Tracks.DuplicateTrack)
                }
                QQC.Button {
                    objectName: "replaceTrackMove"
                    text: qsTr("Replace")
                    onClicked: folderPicker.resolveConflict(Tracks.ReplaceTrack)
                }
            }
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
            Kirigami.InlineMessage {
                objectName: "deleteTrackFolderError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: page.tracks.error
                visible: text.length > 0
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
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
                    page.exportFiles(page.selectedFiles(), true)
                }
            }
            QQC.ItemDelegate {
                objectName: "uploadSelectedTracksToOsm"
                Layout.fillWidth: true
                text: qsTr("Upload to OpenStreetMap…")
                visible: page.osmGpxUpload?.account.available ?? false
                onClicked: {
                    selectionMenu.close()
                    const selected = page.selectedFiles()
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
                    const selected = page.selectedFiles()
                    if (selected.length > 0) {
                        batchAppearance.pendingFiles = selected
                        batchAppearance.open()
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
                    const selected = page.selectedFiles()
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

    QQC.Dialog {
        id: batchAppearance
        objectName: "batchTrackAppearance"
        title: qsTr("Track appearance")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        property var pendingFiles: []
        onAboutToShow: {
            batchAppearanceScroll.contentItem.contentY = 0
            batchColor.currentIndex = 0
            batchWidth.currentIndex = 0
            batchColoring.currentIndex = 0
            batchPalette.currentIndex = 0
            batchArrows.currentIndex = 0
            batchLineStyle.currentIndex = 0
            batchSplit.currentIndex = 0
            batchSplitInterval.value = 1000
            batchEndpoints.currentIndex = 0
            batch3d.currentIndex = 0
            batch3dLine.currentIndex = 0
            batch3dWall.currentIndex = 0
            batchHeightEnabled.checked = false
            batchScaleEnabled.checked = false
            batchHeight.value = 1000
            batchScale.value = 10
            batchCustomWidth.value = 6
        }
        contentItem: QQC.ScrollView {
          id: batchAppearanceScroll
          objectName: "batchTrackAppearanceScroll"
          implicitHeight: Math.min(page.height * 0.72, batchAppearanceContent.implicitHeight)
          clip: true
          ColumnLayout {
            id: batchAppearanceContent
            width: parent.width
            QQC.Label { text: qsTr("Coloring") }
            QQC.ComboBox {
                id: batchColoring
                objectName: "batchTrackColoring"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track coloring")
                textRole: "name"; valueRole: "value"
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "batchTrackColoring-" + modelData.value
                    width: batchColoring.width
                    text: modelData.name
                }
                model: [
                    { name: qsTr("Unchanged"), value: "unchanged" },
                    { name: qsTr("Solid color"), value: "" },
                    { name: qsTr("Speed"), value: "speed" },
                    { name: qsTr("Elevation"), value: "elevation" },
                    { name: qsTr("Slope"), value: "slope" },
                    { name: qsTr("Surface"), value: "routeInfo_surface" },
                    { name: qsTr("Road type"), value: "routeInfo_roadClass" },
                    { name: qsTr("Smoothness"), value: "routeInfo_smoothness" },
                    { name: qsTr("Surface firmness"), value: "routeInfo_tracktype" },
                    { name: qsTr("Winter and ice roads"), value: "routeInfo_winter_ice_road" }
                ]
                onActivated: {
                    if (currentValue === "speed" || currentValue === "elevation" || currentValue === "slope" || currentValue.startsWith("routeInfo_"))
                        batchLineStyle.currentIndex = 1
                }
            }
            QQC.Label {
                visible: batchPalette.visible
                text: qsTr("Gradient palette")
            }
            QQC.ComboBox {
                id: batchPalette
                objectName: "batchTrackPalette"
                Layout.fillWidth: true
                visible: batchColoring.currentValue === "speed" || batchColoring.currentValue === "elevation"
                    || batchColoring.currentValue === "slope"
                Accessible.name: qsTr("Track gradient palette")
                textRole: "name"; valueRole: "value"
                model: [{ name: qsTr("Unchanged"), value: "unchanged" }].concat(
                           page.tracks.gradientPalettes(batchColoring.currentValue ?? ""))
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "batchTrackPalette-" + modelData.value
                    width: batchPalette.width
                    text: modelData.name
                }
            }
            QQC.Label { text: qsTr("Color") }
            QQC.ComboBox {
                id: batchColor
                objectName: "batchTrackColor"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track color")
                textRole: "name"; valueRole: "value"
                model: [
                    { name: qsTr("Unchanged"), value: "unchanged" },
                    { name: qsTr("Original"), value: "" },
                    { name: qsTr("Dark yellow"), value: "#eecc22" },
                    { name: qsTr("Red"), value: "#d00d0d" },
                    { name: qsTr("Orange"), value: "#ff5020" },
                    { name: qsTr("Yellow"), value: "#eeee10" },
                    { name: qsTr("Light green"), value: "#88e030" },
                    { name: qsTr("Green"), value: "#00842b" },
                    { name: qsTr("Light blue"), value: "#10c0f0" },
                    { name: qsTr("Blue"), value: "#1010a0" },
                    { name: qsTr("Purple"), value: "#a71de1" },
                    { name: qsTr("Pink"), value: "#e044bb" },
                    { name: qsTr("Brown"), value: "#8e2512" },
                    { name: qsTr("Black"), value: "#000001" }
                ]
            }
            QQC.Label { text: qsTr("Width") }
            QQC.ComboBox {
                id: batchWidth
                objectName: "batchTrackWidth"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track width")
                textRole: "name"; valueRole: "value"
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    required property int index
                    objectName: "batchTrackWidth-" + modelData.value
                    width: batchWidth.width
                    text: modelData.name
                    highlighted: batchWidth.highlightedIndex === index
                }
                model: [
                    { name: qsTr("Unchanged"), value: "unchanged" },
                    { name: qsTr("Original"), value: "" },
                    { name: qsTr("Thin"), value: "thin" },
                    { name: qsTr("Medium"), value: "medium" },
                    { name: qsTr("Bold"), value: "bold" },
                    { name: qsTr("Custom"), value: "custom" }
                ]
            }
            QQC.SpinBox {
                id: batchCustomWidth
                objectName: "batchCustomTrackWidth"
                Accessible.name: qsTr("Custom track width")
                Layout.fillWidth: true
                visible: batchWidth.currentValue === "custom"
                from: 1; to: 24; editable: true
            }
            QQC.ComboBox {
                id: batchLineStyle
                objectName: "batchTrackLineStyle"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track line style")
                textRole: "name"; valueRole: "value"
                model: [
                    { name: qsTr("Line: Unchanged"), value: "unchanged" },
                    { name: qsTr("Line: Solid"), value: "solid" },
                    { name: qsTr("Line: Dashed"), value: "dashed" },
                    { name: qsTr("Line: Dotted"), value: "dotted" }
                ]
                onActivated: {
                    if (currentValue === "dashed" || currentValue === "dotted")
                        batchColoring.currentIndex = 1
                }
            }
            QQC.Label { text: qsTr("Direction arrows") }
            QQC.ComboBox {
                id: batchArrows
                objectName: "batchTrackArrows"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track direction arrows")
                textRole: "name"; valueRole: "value"
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "batchTrackArrows-" + modelData.value
                    width: batchArrows.width
                    text: modelData.name
                }
                model: [
                    { name: qsTr("Unchanged"), value: "unchanged" },
                    { name: qsTr("Show"), value: "show" },
                    { name: qsTr("Hide"), value: "hide" }
                ]
            }
            QQC.ComboBox {
                id: batchEndpoints
                objectName: "batchTrackEndpoints"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track start and finish")
                textRole: "name"; valueRole: "value"
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "batchTrackEndpoints-" + modelData.value
                    width: batchEndpoints.width
                    text: modelData.name
                }
                model: [
                    { name: qsTr("Start/finish: Unchanged"), value: "unchanged" },
                    { name: qsTr("Start/finish: Show"), value: "show" },
                    { name: qsTr("Start/finish: Hide"), value: "hide" }
                ]
            }
            QQC.ComboBox {
                id: batch3d
                objectName: "batchTrack3d"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track 3D visualization")
                textRole: "name"; valueRole: "value"
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "batchTrack3d-" + modelData.value
                    width: batch3d.width
                    text: modelData.name
                }
                model: [
                    { name: qsTr("3D: Unchanged"), value: "unchanged" },
                    { name: qsTr("3D: None"), value: "" },
                    { name: qsTr("3D: Altitude"), value: "altitude" },
                    { name: qsTr("3D: Speed"), value: "speed" },
                    { name: qsTr("3D: Heart rate"), value: "heart_rate" },
                    { name: qsTr("3D: Bicycle cadence"), value: "cadence" },
                    { name: qsTr("3D: Bicycle power"), value: "power" },
                    { name: qsTr("3D: Temperature"), value: "temperature" },
                    { name: qsTr("3D: Sensor speed"), value: "sensor_speed" },
                    { name: qsTr("3D: Fixed height"), value: "fixed_height" }
                ]
            }
            QQC.ComboBox {
                id: batch3dLine
                objectName: "batchTrack3dLine"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track 3D line position")
                textRole: "name"; valueRole: "value"
                model: [
                    { name: qsTr("Line: Unchanged"), value: "unchanged" },
                    { name: qsTr("Line: Top"), value: "top" },
                    { name: qsTr("Line: Bottom"), value: "bottom" },
                    { name: qsTr("Line: Top and bottom"), value: "top_bottom" }
                ]
            }
            QQC.ComboBox {
                id: batch3dWall
                objectName: "batchTrack3dWall"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track 3D wall color")
                textRole: "name"; valueRole: "value"
                model: [
                    { name: qsTr("Wall: Unchanged"), value: "unchanged" },
                    { name: qsTr("Wall: None"), value: "none" },
                    { name: qsTr("Wall: Solid"), value: "solid" },
                    { name: qsTr("Wall: Upward gradient"), value: "upward_gradient" },
                    { name: qsTr("Wall: Downward gradient"), value: "downward_gradient" },
                    { name: qsTr("Wall: Altitude"), value: "altitude" },
                    { name: qsTr("Wall: Speed"), value: "speed" },
                    { name: qsTr("Wall: Slope"), value: "slope" }
                ]
            }
            QQC.CheckBox {
                id: batchHeightEnabled
                objectName: "batchTrack3dHeightEnabled"
                text: qsTr("Change wall height (meters)")
            }
            QQC.SpinBox {
                id: batchHeight
                objectName: "batchTrack3dHeight"
                Accessible.name: qsTr("Track wall height in meters")
                enabled: batchHeightEnabled.checked
                from: 1; to: 10000; editable: true
            }
            QQC.CheckBox {
                id: batchScaleEnabled
                objectName: "batchTrack3dScaleEnabled"
                text: qsTr("Change vertical exaggeration (tenths)")
            }
            QQC.SpinBox {
                id: batchScale
                objectName: "batchTrack3dScale"
                Accessible.name: qsTr("Track vertical exaggeration in tenths")
                enabled: batchScaleEnabled.checked
                from: 1; to: 100; editable: true
            }
            QQC.ComboBox {
                id: batchSplit
                objectName: "batchTrackSplit"
                Accessible.name: qsTr("Track split")
                Layout.fillWidth: true
                textRole: "name"; valueRole: "value"
                model: [
                    { name: qsTr("Split: Unchanged"), value: "unchanged" },
                    { name: qsTr("Split: None"), value: "no_split" },
                    { name: qsTr("Split: Distance (meters)"), value: "distance" },
                    { name: qsTr("Split: Time (seconds)"), value: "time" },
                    { name: qsTr("Split: Uphill and downhill"), value: "uphill_downhill" }
                ]
            }
            QQC.SpinBox {
                id: batchSplitInterval
                objectName: "batchTrackSplitInterval"
                Accessible.name: batchSplit.currentValue === "time"
                                 ? qsTr("Track split interval in seconds")
                                 : qsTr("Track split interval in meters")
                visible: batchSplit.currentValue === "distance" || batchSplit.currentValue === "time"
                from: 1; to: 100000; editable: true
            }
            Kirigami.InlineMessage {
                objectName: "batchTrackAppearanceError"
                Layout.fillWidth: true
                visible: page.tracks.error.length > 0
                text: page.tracks.error
                type: Kirigami.MessageType.Error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "applyBatchTrackAppearance"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Apply")
                onClicked: {
                    const changes = {}
                    if (batchColor.currentValue !== "unchanged")
                        changes.color = batchColor.currentValue
                    if (batchColoring.currentValue !== "unchanged")
                        changes.coloring = batchColoring.currentValue
                    if (batchPalette.visible && batchPalette.currentValue !== "unchanged")
                        changes.gradientPalette = batchPalette.currentValue
                    if (batchArrows.currentValue !== "unchanged")
                        changes.showArrows = batchArrows.currentValue === "show"
                    if (batchLineStyle.currentValue !== "unchanged")
                        changes.lineStyle = batchLineStyle.currentValue
                    if (batchEndpoints.currentValue !== "unchanged")
                        changes.showStartFinish = batchEndpoints.currentValue === "show"
                    if (batch3d.currentValue !== "unchanged")
                        changes.visualization = batch3d.currentValue
                    if (batch3dLine.currentValue !== "unchanged")
                        changes.linePosition = batch3dLine.currentValue
                    if (batch3dWall.currentValue !== "unchanged")
                        changes.wallColor = batch3dWall.currentValue
                    if (batchHeightEnabled.checked)
                        changes.fixedHeight = batchHeight.value
                    if (batchScaleEnabled.checked)
                        changes.exaggeration = batchScale.value / 10
                    if (batchSplit.currentValue !== "unchanged")
                        changes.split = { type: batchSplit.currentValue, interval: batchSplitInterval.value }
                    if (batchWidth.currentValue !== "unchanged")
                        changes.width = batchWidth.currentValue === "custom"
                            ? String(batchCustomWidth.value) : batchWidth.currentValue
                    if (page.tracks.setBatchAppearance(batchAppearance.pendingFiles, changes)) {
                        batchAppearance.close()
                        page.finishSelection()
                    }
                }
            }
          }
        }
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
                    page.deleteSelection()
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
        onAccepted: {
            if (page.placeBackup.exportTracks(sourceFiles, selectedFile)) {
                if (selectionSnapshot !== null && page.selection === selectionSnapshot)
                    page.finishSelection()
            } else {
                page.selectionError = page.placeBackup.error
            }
        }
    }

    QQC.Popup {
        id: sortDialog
        objectName: "trackSortDialog"
        property bool subfolders: false
        readonly property bool compact: parent.width < Kirigami.Units.gridUnit * 36
        readonly property color foreground: Kirigami.Theme.textColor
        readonly property color accent: Kirigami.Theme.backgroundColor.hslLightness < 0.5
            ? "#ffae25" : "#915000"
        readonly property var sortIcons: ({
            [Tracks.Nearest]: "find-location",
            [Tracks.NearestToMapCenter]: "map-flat",
            [Tracks.LastModified]: "clock",
            [Tracks.NameAscending]: "view-sort-ascending-name",
            [Tracks.NameDescending]: "view-sort-descending-name",
            [Tracks.DateAscending]: "view-calendar",
            [Tracks.DateDescending]: "view-calendar",
            [Tracks.DistanceDescending]: "view-sort-descending",
            [Tracks.DistanceAscending]: "view-sort-ascending",
            [Tracks.DurationDescending]: "chronometer",
            [Tracks.DurationAscending]: "chronometer",
            [Tracks.ValueDescending]: "view-sort-descending",
            [Tracks.ValueAscending]: "view-sort-ascending"
        })
        parent: QQC.Overlay.overlay
        width: compact ? parent.width : Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        height: Math.min(implicitHeight, parent.height)
        x: (parent.width - width) / 2
        y: compact ? parent.height - height : (parent.height - height) / 2
        modal: true
        focus: true
        padding: compact ? 0 : Kirigami.Units.largeSpacing
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        onAboutToShow: sortOptions.contentItem.contentY = 0

        function start(sortSubfolders: bool) {
            subfolders = sortSubfolders
            open()
        }

        contentItem: ColumnLayout {
            spacing: 0
            QQC.Label {
                text: sortDialog.subfolders ? qsTr("Sort subfolders") : qsTr("Sort by")
                Accessible.role: Accessible.Heading
                Layout.fillWidth: true
                Layout.margins: sortDialog.compact ? 16 : Kirigami.Units.largeSpacing
                font: sortDialog.compact ? Qt.font({pixelSize: 16}) : Kirigami.Theme.defaultFont
                color: Qt.alpha(sortDialog.foreground, 0.78)
                wrapMode: Text.Wrap
            }
            QQC.ScrollView {
                id: sortOptions
                objectName: "trackSortOptions"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: options.implicitHeight
                contentWidth: availableWidth
                clip: true
                ColumnLayout {
                    id: options
                    width: parent.width
                    spacing: 0
                    Repeater {
                        model: trackList.sortOptions
                        QQC.RadioDelegate {
                            id: option
                            required property var modelData
                            objectName: "trackSortOption" + modelData.mode
                            focusPolicy: Qt.StrongFocus
                            Layout.fillWidth: true
                            text: modelData.label
                            checked: !sortDialog.subfolders && trackList.sortMode === modelData.mode
                            icon.name: sortDialog.compact ? sortDialog.sortIcons[modelData.mode] : ""
                            icon.width: 24
                            icon.height: 24
                            icon.color: checked ? sortDialog.accent : Qt.alpha(sortDialog.foreground, 0.68)
                            font: sortDialog.compact ? Qt.font({pixelSize: 16}) : Kirigami.Theme.defaultFont
                            leftPadding: sortDialog.compact ? 16 : Kirigami.Units.largeSpacing
                            rightPadding: sortDialog.compact ? 16 : Kirigami.Units.largeSpacing * 2
                            spacing: sortDialog.compact ? 32 : Kirigami.Units.smallSpacing
                            implicitHeight: Math.max(sortDialog.compact ? 48 : 0,
                                                     implicitContentHeight + topPadding + bottomPadding)
                            contentItem: RowLayout {
                                spacing: option.spacing

                                Kirigami.Icon {
                                    objectName: "trackSortIcon" + option.modelData.mode
                                    source: option.icon.name
                                    color: option.icon.color
                                    isMask: true
                                    visible: sortDialog.compact
                                    Layout.preferredWidth: option.icon.width
                                    Layout.preferredHeight: option.icon.height
                                }
                                QQC.Label {
                                    text: option.text
                                    font: option.font
                                    color: sortDialog.foreground
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                }
                            }
                            indicator: QQC.Label {
                                objectName: "trackSortCheck" + modelData.mode
                                x: parent.width - width - Kirigami.Units.largeSpacing
                                anchors.verticalCenter: parent.verticalCenter
                                text: "✓"
                                color: Kirigami.Theme.highlightColor
                                visible: !sortDialog.compact && parent.checked
                            }
                            Rectangle {
                                objectName: "trackSortDivider" + modelData.mode
                                x: sortDialog.compact && !option.mirrored ? 72 : 0
                                y: parent.height - height
                                width: parent.width - (sortDialog.compact ? 72 : 0)
                                height: 1
                                color: Kirigami.Theme.textColor
                                opacity: 0.15
                                visible: modelData.mode === Tracks.LastModified
                                    || modelData.mode === Tracks.NameDescending
                                    || modelData.mode === Tracks.DateDescending
                                    || modelData.mode === Tracks.DistanceAscending
                            }
                            onClicked: {
                                const saved = sortDialog.subfolders
                                    ? page.tracks.setSubfolderSortMode(page.folder, modelData.mode)
                                    : trackList.setSortMode(modelData.mode)
                                if (saved)
                                    sortDialog.close()
                                checked = Qt.binding(() => !sortDialog.subfolders && trackList.sortMode === modelData.mode)
                            }
                        }
                    }
                }
            }
            QQC.Button {
                id: cancelSort
                objectName: "cancelTrackSort"
                text: qsTr("Cancel")
                Layout.fillWidth: true
                Layout.margins: sortDialog.compact ? 16 : 0
                Layout.minimumHeight: sortDialog.compact ? 36 : 0
                onClicked: sortDialog.close()
                contentItem: QQC.Label {
                    text: cancelSort.text
                    font: cancelSort.font
                    color: sortDialog.compact ? sortDialog.accent : cancelSort.palette.buttonText
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    TrackList {
        id: trackList
        tracks: page.supportedSmartFolder ? page.tracks : null
        folder: page.folder
        smartFolder: page.smartFolder
        searching: page.filtering
        criteria: page.trackCriteria
        organization: page.organization
        group: page.organizedGroup?.key ?? ""
        reference: sortMode === Tracks.Nearest && page.mapLocation
            && page.mapLocation.coordinate.isValid
            ? page.mapLocation.coordinate : QtPositioning.coordinate(page.mapCenter.y, page.mapCenter.x)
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
                    onClicked: page.toggleAll()
                }
                Item { Layout.fillWidth: true }
                QQC.ToolButton {
                    objectName: "showSelectedTracks"
                    text: qsTr("Show on map")
                    enabled: page.selectionCount > 0
                    onClicked: {
                        const selected = page.selectedFiles()
                        if (selected.length === 0)
                            page.selectionError = qsTr("There are no tracks in the selection.")
                        else if (page.tracks.showFiles(selected))
                            page.finishSelection()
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
                    onClicked: page.closeResults()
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
                            onTriggered: page.exportFiles(page.tracks.filesInFolders([page.folder]), false)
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
                    onClicked: page.showResults(page.smartFolders.criteria(modelData), modelData)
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
                            page.modifySelection("folders", modelData, true)
                    }
                    onClicked: {
                        if (page.selecting) {
                            page.modifySelection("folders", modelData, false)
                        } else {
                            page.folder = modelData
                            files.positionViewAtBeginning()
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
                        onClicked: page.modifySelection("folders", folderEntry.modelData, false)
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
                            page.modifySelection("groups", modelData.key, true)
                    }
                    onClicked: {
                        if (page.selecting) {
                            page.modifySelection("groups", modelData.key, false)
                        } else {
                            page.organizedGroup = modelData
                            files.positionViewAtBeginning()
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
                        onClicked: page.modifySelection("groups", groupEntry.modelData.key, false)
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
                    page.modifySelection("tracks", fileName, true)
            }
            onClicked: {
                if (page.selecting) {
                    page.modifySelection("tracks", fileName, false)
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
                onClicked: page.modifySelection("tracks", entry.fileName, false)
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

import QtQuick
import QtPositioning
import Osmlin

QtObject {
    id: browsing

    required property Tracks tracks
    property MapLocation mapLocation
    property point mapCenter
    property string folder: ""
    property bool filtering: false
    property var criteria: ({})
    property string smartFolder: ""
    property var group: null
    property var organization: ({})
    readonly property SmartTrackFolders smartFolders: tracks?.smartFolders ?? null
    readonly property var savedSmartFolders: smartFolders?.names ?? []
    readonly property bool supportedSmartFolder: !smartFolder
        || (savedSmartFolders.includes(smartFolder) && smartFolders.isSupported(smartFolder))
    readonly property var subfolders: filtering ? []
        : (tracks?.folders ?? []).filter(path => parentOf(path) === folder)
    readonly property alias list: trackList

    signal scrollToStart()

    function parentOf(path: string): string {
        return path.substring(0, Math.max(0, path.lastIndexOf("/")))
    }

    function updateOrganization() {
        organization = smartFolder ? smartFolders?.organization(smartFolder) ?? {} : {}
    }

    onSmartFolderChanged: updateOrganization()
    onSmartFoldersChanged: updateOrganization()

    property Connections folderChanges: Connections {
        target: browsing.smartFolders
        function onChanged() { browsing.updateOrganization() }
    }

    function showResults(newCriteria: var, name: string) {
        group = null
        criteria = newCriteria
        smartFolder = name
        filtering = true
        scrollToStart()
    }

    function closeResults() {
        if (group) {
            group = null
            scrollToStart()
            return
        }
        filtering = false
        smartFolder = ""
        criteria = ({})
        scrollToStart()
    }

    function openGroup(newGroup: var) {
        group = newGroup
        scrollToStart()
    }

    function openFolder(path: string) {
        folder = path
        scrollToStart()
    }

    function organizationSaved() {
        scrollToStart()
    }

    function upFolder() {
        folder = parentOf(folder)
    }

    function deleteSmartFolder(): bool {
        if (!smartFolders.remove(smartFolder))
            return false
        closeResults()
        return true
    }

    property TrackList trackModel: TrackList {
        id: trackList
        tracks: browsing.supportedSmartFolder ? browsing.tracks : null
        folder: browsing.folder
        smartFolder: browsing.smartFolder
        searching: browsing.filtering
        criteria: browsing.criteria
        organization: browsing.organization
        group: browsing.group?.key ?? ""
        reference: sortMode === Tracks.Nearest && browsing.mapLocation
            && browsing.mapLocation.coordinate.isValid
            ? browsing.mapLocation.coordinate : QtPositioning.coordinate(browsing.mapCenter.y, browsing.mapCenter.x)
    }
}

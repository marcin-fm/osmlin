pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "trackVisibilityDialog"

    required property Tracks tracks
    property TrackRecorder recorder: null
    property ApplicationProfiles profiles: null
    signal notificationRequested(string message)
    property bool originalRecording: false
    property bool draftRecording: false
    property string scopeTitle
    property var scopeCriteria: ({})
    property var scopeOrganization: ({})
    property string scopeGroup
    property var original: []
    property var draft: []
    property string error
    property var tabFiles: []
    readonly property bool dirty: (recorder !== null && originalRecording !== draftRecording)
        || original.length !== draft.length
        || original.some(file => !draft.includes(file))
    readonly property bool allSelected: tabFiles.length > 0 && tabFiles.every(file => draft.includes(file))

    function stage(files: var, selected: bool) {
        if (selected)
            draft = draft.concat(files.filter(file => !draft.includes(file)))
        else
            draft = draft.filter(file => !files.includes(file))
    }

    function start(title: string, criteria: var, organization: var, group: var) {
        scopeTitle = title
        scopeCriteria = criteria
        scopeOrganization = organization ?? {}
        scopeGroup = group ?? ""
        original = tracks.shownFiles.slice()
        draft = original.slice()
        originalRecording = recorder?.shown ?? false
        draftRecording = originalRecording
        tabs.currentIndex = title ? 2 : 0
        updateTab()
        if (title)
            stage(tabFiles, true)
        error = ""
        open()
    }

    function quickAction(files: var, ask: bool): var {
        if (ask)
            return { ask: true }
        const existing = files.filter(file => file === "@current-recording"
            ? recorder !== null : tracks && tracks.rowForFile(file) >= 0)
        if (!existing.length)
            return { ask: true }
        const shown = (tracks?.shownFiles ?? []).concat(recorder?.shown ? ["@current-recording"] : [])
        return { ask: false, existing, shown, hide: existing.every(file => shown.includes(file)) }
    }

    function selectedQuickAction(): var {
        return quickAction(profiles?.trackQuickActionChoices ?? [],
                           profiles?.trackQuickActionAsk ?? false)
    }

    function quickActionName(action: string): var {
        if (action === "gpx.showhide")
            return (tracks?.shownFiles.length ?? 0) > 0 ? qsTranslate("Main", "Hide all tracks")
                                                         : qsTranslate("Main", "Show all tracks")
        if (action === "tracks.showhide") {
            const selected = selectedQuickAction()
            if (selected.ask)
                return qsTranslate("Main", "Select tracks on map")
            return selected.hide ? qsTranslate("Main", "Hide selected tracks")
                                 : qsTranslate("Main", "Show selected tracks")
        }
        return undefined
    }

    function dispatchQuickAction(action: string): bool {
        if (action === "gpx.showhide") {
            tracks?.toggleAllShown()
            return true
        }
        if (action !== "tracks.showhide")
            return false
        if (tracks) {
            const result = toggleQuickAction(selectedQuickAction())
            if (result !== null)
                notificationRequested(result)
        }
        return true
    }

    function toggleQuickAction(action: var): var {
        if (action.ask) {
            start("", {}, {}, "")
            return null
        }

        const existing = action.existing
        const shown = action.shown
        const next = action.hide ? shown.filter(file => !existing.includes(file))
            : shown.concat(existing.filter(file => !shown.includes(file)))
        const previousTracks = tracks.shownFiles.slice()
        if (!tracks.setShownFiles(next.filter(file => file !== "@current-recording")))
            return tracks.error

        if (recorder && existing.includes("@current-recording")) {
            recorder.shown = next.includes("@current-recording")
            if (recorder.shown !== next.includes("@current-recording")) {
                const error = recorder.error
                if (!tracks.setShownFiles(previousTracks))
                    return qsTranslate("Main", "%1 Track visibility could not be restored: %2")
                        .arg(error).arg(tracks.error)
                return error
            }
        }
        return null
    }

    title: qsTr("Tracks on map")
    modal: true

    function updateTab() {
        if (!tabs || !tracksList || !area)
            return
        area.criteria = tabs.currentIndex === 0 ? { visible: true }
            : tabs.currentIndex === 2 ? scopeCriteria : {}
        area.organization = tabs.currentIndex === 2 ? scopeOrganization : {}
        area.group = tabs.currentIndex === 2 ? scopeGroup : ""
        tabFiles = area.fileNames()
        tracksList.positionViewAtBeginning()
    }

    Connections {
        target: dialog.tracks
        function onTracksRelocated() { dialog.close() }
        function onRowsInserted() { dialog.close() }
        function onRowsRemoved() { dialog.close() }
    }

    contentItem: ColumnLayout {
        QQC.CheckBox {
            objectName: "stageCurrentRecordingVisibility"
            visible: dialog.recorder !== null
            text: qsTr("Current track recording")
            Accessible.name: qsTr("Show current track recording on map")
            checked: dialog.draftRecording
            onToggled: dialog.draftRecording = checked
        }
        QQC.TabBar {
            id: tabs
            Layout.fillWidth: true
            onCurrentIndexChanged: dialog.updateTab()

            QQC.TabButton {
                objectName: "visibleTracksTab"
                text: qsTr("On map")
            }
            QQC.TabButton {
                objectName: "allVisibilityTracksTab"
                text: qsTr("All tracks")
            }
            QQC.TabButton {
                objectName: "folderVisibilityTracksTab"
                width: visible ? implicitWidth : 0
                visible: dialog.scopeTitle.length > 0
                text: qsTr("Folder")
                Accessible.name: qsTr("Folder: %1").arg(dialog.scopeTitle)
            }
        }

        QQC.Label {
            Layout.fillWidth: true
            visible: tabs.currentIndex === 2
            text: dialog.scopeTitle
            textFormat: Text.PlainText
            elide: Text.ElideRight
        }

        ListView {
            id: tracksList
            objectName: "visibilityTrackList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 16,
                Math.max(Kirigami.Units.gridUnit * 5, dialog.parent.height - Kirigami.Units.gridUnit * 12))
            clip: true
            model: TrackList {
                id: area
                tracks: dialog.tracks
                searching: true
            }
            QQC.ScrollBar.vertical: QQC.ScrollBar {}

            delegate: QQC.CheckDelegate {
                required property string name
                required property string fileName
                objectName: "stageTrackVisibility-" + fileName
                width: tracksList.width
                text: fileName.includes("/") ? fileName : name
                Accessible.name: qsTr("Show track on map: %1").arg(text)
                checked: dialog.draft.includes(fileName)
                onToggled: dialog.stage([fileName], checked)
            }
            Kirigami.PlaceholderMessage {
                anchors.centerIn: parent
                width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, implicitWidth)
                visible: tracksList.count === 0
                text: tabs.currentIndex === 0 ? qsTr("No tracks on the map") : qsTr("No tracks")
                explanation: tabs.currentIndex === 0 ? qsTr("Select tracks from All tracks to show them.")
                    : ""
            }
        }

        Kirigami.InlineMessage {
            objectName: "trackVisibilityError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            text: dialog.error
            visible: text.length > 0
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        RowLayout {
            Layout.fillWidth: true
            QQC.Button {
                objectName: "stageAllTrackVisibility"
                text: dialog.allSelected
                    ? (tabs.currentIndex === 0 ? qsTr("Hide all") : qsTr("Deselect all"))
                    : qsTr("Select all")
                enabled: dialog.tabFiles.length > 0
                onClicked: dialog.stage(dialog.tabFiles, !dialog.allSelected)
            }
            Item { Layout.fillWidth: true }
            QQC.Button {
                objectName: "cancelTrackVisibility"
                text: qsTr("Cancel")
                onClicked: dialog.reject()
            }
            QQC.Button {
                objectName: "applyTrackVisibility"
                text: qsTr("Apply")
                enabled: dialog.dirty
                onClicked: {
                    if (!dialog.tracks.setShownFiles(dialog.draft)) {
                        dialog.error = dialog.tracks.error
                    } else if (dialog.recorder !== null) {
                        dialog.recorder.shown = dialog.draftRecording
                        if (dialog.recorder.shown !== dialog.draftRecording) {
                            const error = dialog.recorder.error
                            dialog.error = dialog.tracks.setShownFiles(dialog.original) ? error
                                : qsTr("%1 Track visibility could not be restored: %2").arg(error).arg(dialog.tracks.error)
                        } else
                            dialog.accept()
                    } else {
                        dialog.accept()
                    }
                }
            }
        }
    }
}

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "trackActivityDialog"

    required property var catalog
    property string currentActivity
    property bool batch: false
    property string error
    readonly property var results: {
        const query = search.text.trim().toLocaleLowerCase()
        return query ? catalog.filter(activity => activity.label.toLocaleLowerCase().includes(query)
            || activity.group.toLocaleLowerCase().includes(query)) : catalog
    }
    signal chosen(string activity)

    title: qsTr("Select activity")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
    modal: true
    standardButtons: QQC.Dialog.Cancel
    onAboutToShow: {
        search.clear()
        error = ""
        activities.positionViewAtBeginning()
    }
    onOpened: search.forceActiveFocus()

    contentItem: ColumnLayout {
        QQC.TextField {
            id: search
            objectName: "searchTrackActivities"
            Layout.fillWidth: true
            placeholderText: qsTr("Search activities")
            Accessible.name: placeholderText
            onTextChanged: activities.positionViewAtBeginning()
            Keys.onDownPressed: event => {
                if (activities.count > 0) {
                    activities.currentIndex = 0
                    activities.forceActiveFocus()
                    event.accepted = true
                }
            }
        }
        QQC.Label {
            objectName: "trackActivityError"
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        QQC.ItemDelegate {
            objectName: "clearTrackActivity"
            Layout.fillWidth: true
            visible: !search.text.trim()
            text: qsTr("None")
            highlighted: !dialog.batch && !dialog.currentActivity
            onClicked: dialog.chosen("")
        }
        ListView {
            id: activities
            objectName: "trackActivityResults"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, Kirigami.Units.gridUnit * 17, dialog.parent.height / 2)
            clip: true
            model: dialog.results
            activeFocusOnTab: true
            Keys.onUpPressed: event => {
                if (currentIndex <= 0) {
                    search.forceActiveFocus()
                    event.accepted = true
                } else
                    event.accepted = false
            }
            Keys.onReturnPressed: {
                if (currentIndex >= 0 && currentIndex < count)
                    dialog.chosen(dialog.results[currentIndex].id)
            }
            Keys.onEnterPressed: {
                if (currentIndex >= 0 && currentIndex < count)
                    dialog.chosen(dialog.results[currentIndex].id)
            }
            delegate: QQC.ItemDelegate {
                required property var modelData
                objectName: "trackActivity-" + modelData.id
                width: ListView.view.width
                text: qsTr("%1 — %2").arg(modelData.label).arg(modelData.group)
                highlighted: (activities.activeFocus && ListView.isCurrentItem)
                             || (!dialog.batch && dialog.currentActivity === modelData.id)
                onClicked: dialog.chosen(modelData.id)
            }
            QQC.ScrollBar.vertical: QQC.ScrollBar {}
        }
        QQC.Label {
            objectName: "noTrackActivities"
            Layout.fillWidth: true
            visible: dialog.results.length === 0
            text: qsTr("No matching activities")
            Accessible.name: text
            wrapMode: Text.Wrap
        }
    }
}

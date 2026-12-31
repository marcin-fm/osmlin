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
    property bool acceptingInput: false
    readonly property bool compact: QQC.Overlay.overlay
                                    && QQC.Overlay.overlay.height < Kirigami.Units.gridUnit * 13
    readonly property var results: {
        const query = search.text.trim().toLocaleLowerCase()
        return query ? catalog.filter(activity => activity.label.toLocaleLowerCase().includes(query)
            || activity.group.toLocaleLowerCase().includes(query)) : catalog
    }
    signal chosen(string activity)

    title: compact ? "" : qsTr("Select activity")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
    height: QQC.Overlay.overlay
            ? (compact ? Math.max(0, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
                       : Math.min(implicitHeight, Math.max(0, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)))
            : implicitHeight
    modal: true
    standardButtons: compact ? QQC.Dialog.NoButton : QQC.Dialog.Cancel
    onAboutToShow: {
        acceptingInput = true
        search.clear()
        error = ""
        activities.positionViewAtBeginning()
    }
    onAboutToHide: acceptingInput = false
    onOpened: search.forceActiveFocus()

    contentItem: ColumnLayout {
        enabled: dialog.acceptingInput
        Accessible.name: qsTr("Select activity")
        RowLayout {
            Layout.fillWidth: true
            QQC.TextField {
                id: search
                objectName: "searchTrackActivities"
                Layout.fillWidth: true
                placeholderText: qsTr("Search activities")
                Accessible.name: placeholderText
                // The header changes height with the query. Reset after the
                // ListView has incorporated that change into its origin.
                onTextChanged: Qt.callLater(activities.positionViewAtBeginning)
                Keys.onDownPressed: event => {
                    if (activities.count > 0) {
                        activities.currentIndex = 0
                        activities.forceActiveFocus()
                        event.accepted = true
                    }
                }
            }
            QQC.Button {
                objectName: "compactActivityCancel"
                visible: dialog.compact
                text: qsTr("Cancel")
                onClicked: dialog.reject()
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
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            // Share the dialog's right padding between the row and its thumb.
            Layout.rightMargin: -2 * activityScrollBar.width
            Layout.preferredHeight: Math.min(activities.contentHeight, Kirigami.Units.gridUnit * 17, dialog.parent.height / 2)
            ListView {
                id: activities
                objectName: "trackActivityResults"
                anchors.fill: parent
                anchors.rightMargin: activityScrollBar.width
                clip: true
                model: dialog.results
                header: QQC.ItemDelegate {
                    id: clearActivity
                    objectName: "clearTrackActivity"
                    width: activities.width
                    visible: !search.text.trim()
                    height: visible ? implicitHeight : 0
                    text: qsTr("None")
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    Accessible.onPressAction: {
                        if (dialog.acceptingInput && clearActivity.visible)
                            clearActivity.clicked()
                    }
                    highlighted: !dialog.batch && !dialog.currentActivity
                    onClicked: {
                        if (dialog.acceptingInput && visible)
                            dialog.chosen("")
                    }
                }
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
                QQC.ScrollBar.vertical: QQC.ScrollBar {
                    id: activityScrollBar
                    objectName: "trackActivityScrollBar"
                    parent: activities.parent
                    // Keep the thumb accessible beside, not over, selectable rows.
                    interactive: true
                    width: Math.min(implicitWidth, dialog.rightPadding / 2)
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                }
            }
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

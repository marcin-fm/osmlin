import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts

Item {
    id: workflow

    width: 0
    height: 0
    visible: false
    required property var history
    required property var search
    required property real dialogWidth

    function open() { historySettings.open() }

    QQC.Dialog {
        id: historySettings
        objectName: "searchHistorySettingsDialog"
        title: qsTranslate("SearchPage", "Search history")
        anchors.centerIn: QQC.Overlay.overlay
        width: workflow.dialogWidth
        modal: true
        standardButtons: QQC.Dialog.Close
        onOpened: standardButton(QQC.Dialog.Close).objectName = "closeSearchHistorySettings"

        ColumnLayout {
            QQC.Switch {
                objectName: "searchHistoryEnabled"
                text: qsTranslate("SearchPage", "Record search history")
                checked: workflow.history?.enabled ?? false
                onToggled: workflow.history.enabled = checked
            }
            QQC.Button {
                objectName: "clearSearchHistory"
                enabled: (workflow.history?.count ?? 0) > 0 || workflow.search.recentCategories.length > 0
                text: qsTranslate("SearchPage", "Clear history")
                icon.name: "edit-delete"
                onClicked: clearHistory.open()
            }
        }
    }

    QQC.Dialog {
        id: clearHistory
        objectName: "clearSearchHistoryDialog"
        title: qsTranslate("SearchPage", "Clear search history?")
        anchors.centerIn: QQC.Overlay.overlay
        width: workflow.dialogWidth
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        onOpened: {
            standardButton(QQC.Dialog.Yes).objectName = "confirmClearSearchHistory"
            standardButton(QQC.Dialog.Cancel).objectName = "cancelClearSearchHistory"
        }
        onAccepted: {
            if (workflow.search.clearSearchHistory(workflow.history))
                historySettings.close()
        }
        QQC.Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTranslate("SearchPage", "This removes all places and POI filters from your search history.")
        }
    }
}

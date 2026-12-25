pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import QtCore
import org.kde.kirigami as Kirigami

Item {
    id: workflow

    required property var drawer
    required property bool compactLayout
    signal notificationRequested(string message)

    readonly property alias action: languageAction

    Settings {
        id: localeSettings
        category: "localization"
        property string preferredLocale: ""
    }

    function openDialog(): void {
        languageDialog.open()
    }

    Kirigami.Action {
        id: languageAction
        objectName: "displayLanguageAction"
        text: qsTr("Display language")
        icon.name: "preferences-desktop-locale"
        onTriggered: {
            if (!workflow.drawer.isMenu && workflow.drawer.visible) {
                workflow.drawer.openDisplayLanguageAfterClose = true
                workflow.drawer.close()
            } else {
                workflow.openDialog()
            }
        }
    }

    DisplayLanguageDialog {
        id: languageDialog
        compactLayout: workflow.compactLayout
        preferredLocale: localeSettings.preferredLocale
        onLocaleConfirmed: locale => {
            localeSettings.preferredLocale = locale
            localeSettings.sync()
            workflow.notificationRequested(qsTr("Restart osmlin to apply the display language."))
        }
    }
}

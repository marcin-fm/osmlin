pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts

QQC.Dialog {
    id: dialog
    objectName: "displayLanguageDialog"
    title: qsTranslate("Main", "Display language")
    modal: true
    anchors.centerIn: parent
    standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel

    required property string preferredLocale
    signal localeConfirmed(string locale)

    readonly property var choices: [
        {code: "", label: qsTranslate("Main", "System default")},
        {code: "en", label: "English"},
        {code: "fr", label: "Français"},
        {code: "de", label: "Deutsch"},
        {code: "ar", label: "العربية"}
    ]

    onOpened: {
        const index = choices.findIndex(item => item.code === preferredLocale)
        languageChoice.currentIndex = index < 0 ? 0 : index
    }

    onAccepted: {
        const selected = choices[languageChoice.currentIndex]
        if (selected && selected.code !== preferredLocale)
            localeConfirmed(selected.code)
    }

    contentItem: ColumnLayout {
        QQC.Label {
            text: qsTranslate("Main", "Translations are incomplete. Untranslated text appears in English.")
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        QQC.ComboBox {
            id: languageChoice
            objectName: "displayLanguageChoice"
            Layout.fillWidth: true
            model: dialog.choices
            textRole: "label"
        }
    }
}

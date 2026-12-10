pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog
    objectName: "displayLanguageDialog"
    title: qsTranslate("Main", "Display language")
    modal: true
    parent: QQC.Overlay.overlay
    x: (parent.width - width) / 2
    y: compactLayout ? parent.height - height : (parent.height - height) / 2
    margins: compactLayout ? 0 : Kirigami.Units.largeSpacing
    width: compactLayout ? parent.width : implicitWidth
    height: compactLayout ? Math.min(implicitHeight, parent.height) : implicitHeight
    standardButtons: compactLayout ? QQC.Dialog.Apply | QQC.Dialog.Cancel : QQC.Dialog.Ok | QQC.Dialog.Cancel
    onApplied: accept()

    required property string preferredLocale
    required property bool compactLayout
    property string selectedLocale
    signal localeConfirmed(string locale)

    readonly property var choices: [
        {code: "", label: qsTranslate("Main", "System default")},
        {code: "en", label: "English"},
        {code: "fr", label: "Français"},
        {code: "de", label: "Deutsch"},
        {code: "ar", label: "العربية"}
    ]

    onAboutToShow: {
        selectedLocale = choices.some(item => item.code === preferredLocale) ? preferredLocale : ""
        languageOptions.contentY = 0
    }

    onAccepted: {
        if (selectedLocale !== preferredLocale)
            localeConfirmed(selectedLocale)
    }

    contentItem: ColumnLayout {
        QQC.Label {
            text: qsTranslate("Main", "Translations are incomplete. Untranslated text appears in English.")
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        QQC.ComboBox {
            objectName: "displayLanguageChoice"
            visible: !dialog.compactLayout
            Layout.fillWidth: true
            model: dialog.choices
            textRole: "label"
            currentIndex: dialog.choices.findIndex(item => item.code === dialog.selectedLocale)
            onActivated: dialog.selectedLocale = dialog.choices[currentIndex].code
        }
        Flickable {
            id: languageOptions
            objectName: "displayLanguageOptions"
            visible: dialog.compactLayout
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: languageRows.implicitHeight
            contentWidth: width
            contentHeight: languageRows.implicitHeight
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            QQC.ScrollBar.vertical: QQC.ScrollBar {}
            clip: true
            ColumnLayout {
                id: languageRows
                width: languageOptions.width
                spacing: 0
                readonly property real scrollBarGutter: Kirigami.Units.largeSpacing * 2
                Repeater {
                    model: dialog.choices
                    QQC.RadioDelegate {
                        required property var modelData
                        objectName: "displayLanguageRadio-" + modelData.code
                        text: modelData.label
                        checked: dialog.selectedLocale === modelData.code
                        Layout.fillWidth: true
                        Layout.minimumHeight: 48
                        Layout.leftMargin: languageRows.scrollBarGutter
                        Layout.rightMargin: languageRows.scrollBarGutter
                        onClicked: dialog.selectedLocale = modelData.code
                    }
                }
            }
        }
    }
}

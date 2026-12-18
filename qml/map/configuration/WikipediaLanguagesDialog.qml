pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: wikipediaLanguages
    required property MapView mapView
    objectName: "wikipediaLanguagesDialog"
    title: qsTranslate("ConfigureMapPage", "Wikipedia languages")
    modal: true
    anchors.centerIn: QQC.Overlay.overlay
    margins: Kirigami.Units.largeSpacing
    width: Math.min((QQC.Overlay.overlay?.width ?? 400) - 2 * margins, Kirigami.Units.gridUnit * 22)
    height: Math.min((QQC.Overlay.overlay?.height ?? 600) - 2 * margins, Kirigami.Units.gridUnit * 26)
    standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
    Component.onCompleted: {
        standardButton(QQC.Dialog.Ok).objectName = "applyWikipediaLanguages"
        standardButton(QQC.Dialog.Cancel).objectName = "cancelWikipediaLanguages"
    }
    property var selected: []
    onAboutToShow: {
        selected = Array.from(wikipediaLanguages.mapView.wikipediaLanguages)
        wikipediaLanguageSearch.clear()
    }
    onAccepted: wikipediaLanguages.mapView.wikipediaLanguages = selected
    contentItem: ColumnLayout {
        QQC.Label {
            Layout.fillWidth: true
            text: qsTranslate("ConfigureMapPage", "Choose which article languages to show on the map. Leave all unchecked to show every language.")
            wrapMode: Text.Wrap
        }
        QQC.TextField {
            id: wikipediaLanguageSearch
            objectName: "wikipediaLanguageSearch"
            Layout.fillWidth: true
            placeholderText: qsTranslate("ConfigureMapPage", "Search languages")
            Accessible.name: placeholderText
            onTextChanged: wikipediaLanguageList.positionViewAtBeginning()
        }
        QQC.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: wikipediaLanguageList
                objectName: "wikipediaLanguageList"
                clip: true
                model: {
                    const languages = wikipediaLanguages.mapView.wikipediaLanguageOptions()
                    const query = wikipediaLanguageSearch.text.trim().toLocaleLowerCase()
                    return query ? languages.filter(language =>
                        language.name.toLocaleLowerCase().includes(query)
                        || language.id.toLowerCase() === query) : languages
                }
                delegate: Item {
                    required property var modelData
                    width: wikipediaLanguageList.width
                    height: languageChoice.implicitHeight
                    QQC.CheckDelegate {
                        id: languageChoice
                        x: Kirigami.Units.largeSpacing * 2
                        width: Math.max(0, parent.width - 4 * Kirigami.Units.largeSpacing)
                        objectName: "wikipediaLanguage-" + modelData.id
                        text: modelData.name
                        checked: wikipediaLanguages.selected.includes(modelData.id)
                        Rectangle {
                            parent: languageChoice.indicator
                            anchors.fill: parent
                            radius: 4
                            color: "transparent"
                            border.width: 1
                            border.color: Qt.rgba(wikipediaLanguages.Kirigami.Theme.textColor.r,
                                                  wikipediaLanguages.Kirigami.Theme.textColor.g,
                                                  wikipediaLanguages.Kirigami.Theme.textColor.b, 0.65)
                            visible: languageChoice.enabled && !languageChoice.checked
                                     && wikipediaLanguages.Kirigami.Theme.backgroundColor.hslLightness < 0.5
                            Accessible.ignored: true
                        }
                        onToggled: {
                            wikipediaLanguages.selected = checked
                                ? [...wikipediaLanguages.selected, modelData.id]
                                : wikipediaLanguages.selected.filter(id => id !== modelData.id)
                        }
                    }
                }
            }
        }
    }
}

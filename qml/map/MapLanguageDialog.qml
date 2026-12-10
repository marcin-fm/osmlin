pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "mapLanguageDialog"

    required property MapView mapView
    property string pendingLanguage
    property bool pendingTransliterate
    property bool pendingShowLocal

    title: qsTr("Map language")
    anchors.centerIn: QQC.Overlay.overlay
    margins: Kirigami.Units.largeSpacing
    width: Math.min((QQC.Overlay.overlay?.width ?? 400) - 2 * margins, Kirigami.Units.gridUnit * 26)
    height: Math.min((QQC.Overlay.overlay?.height ?? 600) - 2 * margins, Kirigami.Units.gridUnit * 31)
    modal: true
    focus: true

    onOpened: {
        pendingLanguage = mapView.mapLabelLanguage
        pendingTransliterate = mapView.transliterateMapLabels
        pendingShowLocal = mapView.showLocalMapLabels
        search.clear()
        search.forceActiveFocus()
    }

    readonly property var matchingLanguages: {
        const query = search.text.trim().toLocaleLowerCase()
        return mapView.mapLabelLanguages.filter(language => language.name.toLocaleLowerCase().includes(query)
                                                            || language.id.includes(query))
    }

    readonly property bool darkSurface: Kirigami.Theme.backgroundColor.hslLightness < 0.5
    readonly property color uncheckedOutline: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g,
                                                       Kirigami.Theme.textColor.b, 0.65)

    component LanguageOption: QQC.CheckBox {
        id: option
        Rectangle {
            parent: option.indicator
            anchors.fill: parent
            radius: 4
            color: "transparent"
            border.width: 1
            border.color: dialog.uncheckedOutline
            visible: option.enabled && !option.checked && dialog.darkSurface
            Accessible.ignored: true
        }
    }

    contentItem: ColumnLayout {
        QQC.TextField {
            id: search
            Layout.fillWidth: true
            objectName: "mapLanguageFilter"
            placeholderText: qsTr("Search languages")
        }

        QQC.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: languageList
                objectName: "mapLanguageList"
                clip: true
                readonly property real scrollBarGutter: Kirigami.Units.largeSpacing * 2
                model: dialog.matchingLanguages
                delegate: Item {
                    required property var modelData
                    width: ListView.view.width
                    height: languageChoice.implicitHeight
                    QQC.RadioDelegate {
                        id: languageChoice
                        x: languageList.scrollBarGutter
                        width: Math.max(0, parent.width - 2 * languageList.scrollBarGutter)
                        objectName: "mapLanguage-" + modelData.id
                        text: modelData.name
                        checked: dialog.pendingLanguage === modelData.id
                        Rectangle {
                            parent: languageChoice.indicator
                            anchors.fill: parent
                            radius: width / 2
                            color: "transparent"
                            border.width: 1
                            border.color: dialog.uncheckedOutline
                            visible: languageChoice.enabled && !languageChoice.checked && dialog.darkSurface
                            Accessible.ignored: true
                        }
                        onClicked: {
                            dialog.pendingLanguage = modelData.id
                            if (!dialog.mapView.transliterationConfigured)
                                dialog.pendingTransliterate = modelData.id === "en"
                        }
                    }
                }
            }
        }

        LanguageOption {
            id: transliterate
            Layout.fillWidth: true
            objectName: "transliterateMapLanguage"
            visible: dialog.pendingLanguage !== ""
            text: qsTr("Use Latin names when translations are missing")
            checked: dialog.pendingTransliterate
            onToggled: dialog.pendingTransliterate = checked
            contentItem: QQC.Label {
                text: transliterate.text
                leftPadding: transliterate.indicator.width + transliterate.spacing
                wrapMode: Text.Wrap
            }
        }

        LanguageOption {
            Layout.fillWidth: true
            objectName: "showLocalMapLanguage"
            visible: dialog.pendingLanguage !== ""
            text: qsTr("Show local names too")
            checked: dialog.pendingShowLocal
            onToggled: dialog.pendingShowLocal = checked
        }
    }

    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "cancelMapLanguage"
            text: qsTr("Cancel")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
        }
        QQC.Button {
            objectName: "applyMapLanguage"
            text: qsTr("Apply")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
        }
    }
    onAccepted: mapView.setMapLabelPreferences(pendingLanguage,
            pendingLanguage !== "" && pendingTransliterate, pendingLanguage !== "" && pendingShowLocal)
}

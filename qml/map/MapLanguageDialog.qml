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
    width: Math.min(QQC.Overlay.overlay?.width ?? 400, Kirigami.Units.gridUnit * 26)
    height: Math.min(QQC.Overlay.overlay?.height ?? 600, Kirigami.Units.gridUnit * 31)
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
                clip: true
                model: dialog.matchingLanguages
                delegate: QQC.RadioDelegate {
                    required property var modelData
                    objectName: "mapLanguage-" + modelData.id
                    width: ListView.view.width
                    text: modelData.name
                    checked: dialog.pendingLanguage === modelData.id
                    onClicked: {
                        dialog.pendingLanguage = modelData.id
                        if (!dialog.mapView.transliterationConfigured)
                            dialog.pendingTransliterate = modelData.id === "en"
                    }
                }
            }
        }

        QQC.CheckBox {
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

        QQC.CheckBox {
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

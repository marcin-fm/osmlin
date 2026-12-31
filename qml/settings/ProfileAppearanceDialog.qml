pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: appearance
    objectName: "profileAppearanceDialog"
    required property ApplicationProfiles profiles
    required property MapView mapView
    property string profileId
    property string iconId
    property color tint
    property int locationRadiusVisibility
    property int viewAngleVisibility
    title: qsTranslate("ProfilesPage", "Profile appearance")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min((QQC.Overlay.overlay?.width ?? Kirigami.Units.gridUnit * 22)
                    - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    modal: true

    function begin(activeProfile) {
        profileId = activeProfile.id
        iconId = activeProfile.iconId
        tint = activeProfile.color
        locationRadiusVisibility = mapView.locationRadiusVisibility
        viewAngleVisibility = mapView.viewAngleVisibility
        open()
    }

    onAccepted: {
        profiles.updateProfileAppearance(profileId, iconId, tint)
        if (profileId === profiles.active) {
            mapView.locationRadiusVisibility = locationRadiusVisibility
            mapView.viewAngleVisibility = viewAngleVisibility
        }
    }

    contentItem: ColumnLayout {
        QQC.Label { text: qsTranslate("ProfilesPage", "View angle") }
        QQC.ComboBox {
            objectName: "profileViewAngleVisibility"
            Accessible.name: qsTranslate("ProfilesPage", "View angle visibility")
            Layout.fillWidth: true
            model: [
                qsTranslate("ProfilesPage", "Off"),
                qsTranslate("ProfilesPage", "Resting position"),
                qsTranslate("ProfilesPage", "Navigation position"),
                qsTranslate("ProfilesPage", "Resting and navigation")
            ]
            currentIndex: appearance.viewAngleVisibility
            onActivated: appearance.viewAngleVisibility = currentIndex
        }
        QQC.Label { text: qsTranslate("ProfilesPage", "Location radius") }
        QQC.ComboBox {
            objectName: "profileLocationRadiusVisibility"
            Accessible.name: qsTranslate("ProfilesPage", "Location radius visibility")
            Layout.fillWidth: true
            model: [
                qsTranslate("ProfilesPage", "Off"),
                qsTranslate("ProfilesPage", "Resting position"),
                qsTranslate("ProfilesPage", "Navigation position"),
                qsTranslate("ProfilesPage", "Resting and navigation")
            ]
            currentIndex: appearance.locationRadiusVisibility
            onActivated: appearance.locationRadiusVisibility = currentIndex
        }
        QQC.Label { text: qsTranslate("ProfilesPage", "Icon") }
        RowLayout {
            Kirigami.Icon {
                source: appearance.profiles.profileIcons.find(icon => icon.id === appearance.iconId)?.source ?? ""
                isMask: true
                color: appearance.tint
                Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                Layout.preferredHeight: Layout.preferredWidth
            }
            QQC.ComboBox {
                id: appearanceIcon
                objectName: "profileAppearanceIcon"
                Accessible.name: qsTranslate("ProfilesPage", "Profile icon")
                Layout.fillWidth: true
                model: appearance.profiles.profileIcons
                textRole: "label"
                valueRole: "id"
                currentValue: appearance.iconId
                onActivated: appearance.iconId = currentValue
                delegate: QQC.MenuItem {
                    required property var modelData
                    required property int index
                    objectName: "profileAppearanceIcon-" + modelData.id
                    width: ListView.view?.width ?? implicitWidth
                    text: modelData.label
                    highlighted: appearanceIcon.highlightedIndex === index
                }
            }
        }
        QQC.Button {
            objectName: "chooseProfileColor"
            text: qsTranslate("ProfilesPage", "Choose color")
            onClicked: {
                profileTint.selectedColor = appearance.tint
                profileTint.open()
            }
        }
    }

    ResponsiveColorDialog {
        id: profileTint
        objectName: "profileAppearanceColorDialog"
        title: qsTranslate("ProfilesPage", "Profile color")
        onAccepted: appearance.tint = selectedColor
    }

    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "saveProfileAppearance"
            text: qsTranslate("ProfilesPage", "Save")
            onClicked: appearance.accept()
        }
        QQC.Button {
            objectName: "cancelProfileAppearance"
            text: qsTranslate("ProfilesPage", "Cancel")
            onClicked: appearance.reject()
        }
    }
}

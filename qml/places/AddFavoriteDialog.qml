pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "addFavoriteDialog"

    required property Favorites favorites
    required property bool compactLayout
    property point location
    property string initialName
    property string initialGroup
    property string initialColor
    property bool saveFailed: false
    property bool missingName: false
    readonly property string group: favoriteGroup.text.trim()
    readonly property color groupColor: favorites?.groupColor(group) ?? palette.highlight
    readonly property string groupIcon: favorites?.groupIcon(group) || "special_star"
    readonly property string groupShape: favorites?.groupBackground(group) || "circle"
    signal saved()

    function showFor(position: point, name: string, group: string, color: string) {
        location = position
        initialName = name.trim()
        initialGroup = group.trim()
        initialColor = color.trim()
        favoriteName.text = name
        favoriteGroup.text = group
        favoriteDescription.clear()
        favoriteAddress.clear()
        favoriteColor.text = color
        favoriteIcon.clear()
        favoriteShape.currentIndex = 0
        saveFailed = false
        missingName = false
        scroll.contentItem.contentY = 0
        open()
    }

    function requestExit() {
        Qt.inputMethod.hide()
        if (favoriteName.text.trim() !== initialName || group !== initialGroup
                || favoriteColor.text.trim() !== initialColor || favoriteShape.currentIndex !== 0
                || favoriteAddress.text.trim() || favoriteDescription.text.trim() || favoriteIcon.text.trim())
            exitConfirmation.open()
        else
            reject()
    }

    parent: QQC.Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: compactLayout ? parent.width
        : Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 22)
    height: compactLayout ? parent.height : implicitHeight
    margins: compactLayout ? 0 : undefined
    padding: compactLayout ? 0 : undefined
    modal: true
    closePolicy: compactLayout ? QQC.Popup.NoAutoClose
                               : QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
    title: qsTranslate("Main", "Add favorite")
    onOpened: favoriteName.forceActiveFocus()

    Shortcut {
        sequence: StandardKey.Cancel
        enabled: dialog.compactLayout && dialog.opened
                 && !exitConfirmation.visible && !favoriteShape.popup.visible
        onActivated: dialog.requestExit()
    }

    header: Loader {
        sourceComponent: dialog.compactLayout ? phoneHeader : desktopHeader
    }

    Component {
        id: phoneHeader
        QQC.ToolBar {
            RowLayout {
                anchors.fill: parent
                QQC.ToolButton {
                    objectName: "backFromFavorite"
                    implicitWidth: Kirigami.Units.gridUnit * 3
                    implicitHeight: Kirigami.Units.gridUnit * 3
                    icon.name: Qt.application.layoutDirection === Qt.RightToLeft ? "go-next" : "go-previous"
                    Accessible.name: qsTranslate("Main", "Back")
                    onClicked: dialog.requestExit()
                }
                Kirigami.Heading {
                    Layout.fillWidth: true
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    level: 2
                    text: dialog.title
                    elide: Text.ElideRight
                }
            }
        }
    }

    Component {
        id: desktopHeader
        QQC.Label {
            padding: dialog.leftPadding
            text: dialog.title
            font.bold: true
        }
    }

    QQC.Action {
        id: save
        text: qsTranslate("Main", "Save")
        enabled: !!dialog.favorites && favoriteName.text.trim().length > 0
        onTriggered: {
            const appearance = {}
            if (favoriteColor.text.trim()) appearance.color = favoriteColor.text
            if (favoriteIcon.text.trim()) appearance.icon = favoriteIcon.text
            if (favoriteShape.currentIndex > 0) appearance.background = favoriteShape.currentText
            if (dialog.favorites.addFavorite(favoriteName.text, favoriteGroup.text, dialog.location,
                                             favoriteDescription.text, favoriteAddress.text, appearance)) {
                dialog.saved()
                dialog.close()
            } else {
                dialog.saveFailed = true
            }
        }
    }

    contentItem: QQC.ScrollView {
        id: scroll
        objectName: "addFavoriteScroll"
        implicitHeight: Math.min(contentHeight, (dialog.parent?.height ?? 720) * 0.65)
        contentWidth: availableWidth
        contentHeight: fields.implicitHeight + 2 * fields.y
        clip: true
        QQC.ScrollBar.horizontal.policy: QQC.ScrollBar.AlwaysOff

        GridLayout {
            id: fields
            columns: 1
            x: dialog.compactLayout ? 16 : 0
            y: x
            width: scroll.availableWidth - 2 * x
            rowSpacing: dialog.compactLayout ? Kirigami.Units.largeSpacing : Kirigami.Units.smallSpacing

            component SectionLabel: QQC.Label {
                Layout.fillWidth: true
                Layout.topMargin: 8
                visible: dialog.compactLayout
                font.bold: true
                opacity: 0.78
                Accessible.role: Accessible.Heading
            }

            Rectangle {
                Layout.row: 0
                Layout.fillWidth: true
                Layout.preferredHeight: 72
                visible: dialog.compactLayout
                color: "#eae7e4"
                radius: 4

                Shape {
                    id: marker
                    anchors.centerIn: parent
                    width: 36
                    height: 36
                    readonly property string kind: favoriteShape.currentIndex > 0
                        ? favoriteShape.currentText : dialog.groupShape
                    readonly property color tint: favoriteColor.text.trim()
                        ? (Qt.color(favoriteColor.text.trim()) ?? dialog.groupColor) : dialog.groupColor

                    ShapePath {
                        fillColor: marker.tint
                        strokeWidth: -1
                        PathSvg {
                            path: {
                                switch (marker.kind) {
                                case "square": return "M4 0 H32 Q36 0 36 4 V32 Q36 36 32 36 H4 Q0 36 0 32 V4 Q0 0 4 0 Z"
                                case "octagon": return "M11 0 H25 L36 11 V25 L25 36 H11 L0 25 V11 Z"
                                case "comment": return "M4 0 H32 Q36 0 36 4 V27 Q36 31 32 31 H13 L3 36 V31 Q0 31 0 27 V4 Q0 0 4 0 Z"
                                default: return "M18 0 A18 18 0 1 1 18 36 A18 18 0 1 1 18 0 Z"
                                }
                            }
                        }
                    }
                    Image {
                        anchors.centerIn: parent
                        width: 24
                        height: 24
                        visible: (favoriteIcon.text.trim() || dialog.groupIcon) === "special_star"
                        source: "favorite-star.svg"
                    }
                }
            }
            ColumnLayout {
                Layout.row: 1
                Layout.fillWidth: true

                QQC.TextField {
                    id: favoriteName
                    objectName: "favoriteName"
                    Layout.fillWidth: true
                    Layout.minimumHeight: dialog.compactLayout ? 48 : implicitHeight
                    placeholderText: qsTranslate("Main", "Name")
                    Accessible.name: placeholderText
                    onTextChanged: if (text.trim()) dialog.missingName = false
                    onAccepted: if (save.enabled) save.trigger()
                }
                Kirigami.InlineMessage {
                    objectName: "favoriteMissingName"
                    Layout.fillWidth: true
                    visible: dialog.missingName
                    type: Kirigami.MessageType.Error
                    text: qsTr("Please provide a name for the point")
                }
            }
            QQC.TextField {
                id: favoriteAddress
                objectName: "favoriteAddress"
                Layout.fillWidth: true
                Layout.minimumHeight: dialog.compactLayout ? 48 : implicitHeight
                Layout.row: dialog.compactLayout ? 2 : 4
                placeholderText: qsTranslate("Main", "Address")
                Accessible.name: placeholderText
            }
            QQC.TextField {
                id: favoriteDescription
                objectName: "favoriteDescription"
                Layout.fillWidth: true
                Layout.minimumHeight: dialog.compactLayout ? 48 : implicitHeight
                Layout.row: 3
                placeholderText: qsTranslate("Main", "Description")
                Accessible.name: placeholderText
            }
            Kirigami.Separator {
                Layout.row: 4
                Layout.fillWidth: true
                visible: dialog.compactLayout
            }
            SectionLabel {
                Layout.row: 5
                text: qsTr("Select group")
            }
            QQC.TextField {
                id: favoriteGroup
                objectName: "favoriteGroup"
                Layout.row: dialog.compactLayout ? 6 : 2
                Layout.fillWidth: true
                Layout.minimumHeight: dialog.compactLayout ? 48 : implicitHeight
                placeholderText: qsTranslate("Main", "Group (optional)")
                Accessible.name: placeholderText
                onAccepted: if (save.enabled) save.trigger()
            }
            Kirigami.Separator {
                Layout.row: 7
                Layout.fillWidth: true
                visible: dialog.compactLayout
            }
            SectionLabel {
                Layout.row: 8
                text: qsTr("Select icon")
            }
            QQC.TextField {
                id: favoriteIcon
                objectName: "favoriteIcon"
                Layout.row: dialog.compactLayout ? 9 : 6
                Layout.fillWidth: true
                Layout.minimumHeight: dialog.compactLayout ? 48 : implicitHeight
                placeholderText: qsTranslate("Main", "Icon (group default)")
                Accessible.name: placeholderText
            }
            SectionLabel {
                Layout.row: 10
                text: qsTr("Select color")
            }
            QQC.TextField {
                id: favoriteColor
                objectName: "favoriteColor"
                Layout.row: dialog.compactLayout ? 11 : 5
                Layout.fillWidth: true
                Layout.minimumHeight: dialog.compactLayout ? 48 : implicitHeight
                placeholderText: qsTranslate("Main", "Color (group default)")
                Accessible.name: placeholderText
            }
            SectionLabel {
                Layout.row: 12
                text: qsTr("Select shape")
            }
            QQC.ComboBox {
                id: favoriteShape
                objectName: "favoriteShape"
                Layout.row: 13
                Layout.fillWidth: true
                Layout.minimumHeight: dialog.compactLayout ? 48 : implicitHeight
                model: [qsTranslate("Main", "Group default"), "circle", "square", "octagon", "comment"]
                Accessible.name: qsTranslate("Main", "Marker shape")
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property string modelData
                    objectName: "favoriteCreateShape-" + index
                    width: favoriteShape.width
                    text: modelData
                    highlighted: favoriteShape.highlightedIndex === index
                }
            }
            Kirigami.InlineMessage {
                Layout.row: 14
                Layout.fillWidth: true
                visible: !dialog.compactLayout && dialog.saveFailed
                type: Kirigami.MessageType.Error
                text: dialog.favorites ? dialog.favorites.error : ""
            }
            QQC.Button {
                Layout.row: 15
                objectName: dialog.compactLayout ? "" : "saveFavorite"
                visible: !dialog.compactLayout
                Layout.alignment: Qt.AlignRight
                action: save
            }
        }
    }

    footer: Loader {
        sourceComponent: dialog.compactLayout ? phoneFooter : desktopFooter
    }

    Component {
        id: phoneFooter
        QQC.ToolBar {
            padding: Kirigami.Units.largeSpacing
            contentItem: ColumnLayout {
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    visible: dialog.saveFailed
                    type: Kirigami.MessageType.Error
                    text: dialog.favorites ? dialog.favorites.error : ""
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.largeSpacing
                    QQC.Button {
                        objectName: "cancelFavorite"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.minimumHeight: 40
                        text: qsTranslate("Main", "Cancel")
                        onClicked: dialog.requestExit()
                    }
                    QQC.Button {
                        objectName: "saveFavorite"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.minimumHeight: 40
                        action: save
                    }
                }
            }
        }
    }

    Component {
        id: desktopFooter
        QQC.DialogButtonBox {
            standardButtons: QQC.Dialog.Cancel
            onRejected: dialog.reject()
        }
    }

    QQC.Dialog {
        id: exitConfirmation
        objectName: "favoriteExitConfirmation"
        parent: QQC.Overlay.overlay
        width: parent.width
        height: Math.min(implicitHeight, parent.height)
        x: 0
        y: parent.height - height
        margins: 0
        padding: 16
        modal: true
        focus: true
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        // Qt exposes the content's visual parent as the accessible dialog.
        Binding {
            target: exitScroll.parent
            property: "Accessible.name"
            value: exitTitle.text
        }
        onAboutToShow: exitScroll.contentY = 0

        readonly property color actionColor: Kirigami.Theme.backgroundColor.hslLightness < 0.5
            ? "#e09a38" : "#965900"

        component ExitButton: QQC.Button {
            id: control
            Accessible.name: control.text
            property bool primary: false
            Layout.fillWidth: true
            Layout.minimumHeight: 40

            background: Rectangle {
                radius: 4
                color: control.primary ? exitConfirmation.actionColor : Qt.alpha(Kirigami.Theme.textColor, 0.09)
                opacity: control.down ? 0.75 : 1
                border.color: Kirigami.Theme.textColor
                border.width: control.visualFocus ? 1 : 0
            }
            contentItem: QQC.Label {
                text: control.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.bold: true
                color: !control.primary ? exitConfirmation.actionColor
                    : exitConfirmation.actionColor.hslLightness > 0.5 ? "#201a12" : "white"
            }
        }

        contentItem: Flickable {
            id: exitScroll
            implicitHeight: exitContent.implicitHeight
            contentWidth: width
            contentHeight: exitContent.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            QQC.ScrollBar.vertical: QQC.ScrollBar {}

            ColumnLayout {
                id: exitContent
                width: exitScroll.width
                spacing: 16

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    QQC.Label {
                        id: exitTitle
                        Layout.fillWidth: true
                        text: qsTr("Exit without saving?")
                        font.bold: true
                        font.pixelSize: 16
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.Heading
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        text: qsTr("Exit without saving changes?")
                        wrapMode: Text.Wrap
                    }
                }
                ExitButton {
                    objectName: "discardFavorite"
                    Layout.topMargin: 12
                    text: qsTr("Exit")
                    onClicked: {
                        exitConfirmation.close()
                        dialog.reject()
                    }
                }
                ExitButton {
                    objectName: "saveFavoriteFromExit"
                    primary: true
                    text: save.text
                    onClicked: {
                        exitConfirmation.close()
                        if (save.enabled) {
                            save.trigger()
                        } else {
                            dialog.missingName = true
                            scroll.contentItem.contentY = 0
                            favoriteName.forceActiveFocus()
                        }
                    }
                }
                ExitButton {
                    objectName: "keepEditingFavorite"
                    text: qsTranslate("Main", "Cancel")
                    onClicked: exitConfirmation.close()
                }
            }
        }
    }
}

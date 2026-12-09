pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "favoritesPage"

    required property Favorites favorites
    property bool routeStopsAvailable: false
    signal placeChosen(point location, string title, string detail, string address)
    signal routeTargetRequested(point location, string target)
    signal closeRequested()

    title: qsTr("Favorites")
    actions: [
        Kirigami.Action {
            text: qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        },
        Kirigami.Action {
            text: qsTr("Import GPX…")
            icon.name: "document-import"
            onTriggered: importPicker.open()
        },
        Kirigami.Action {
            objectName: "exportFavoritesAction"
            text: qsTr("Export GPX…")
            icon.name: "document-export"
            onTriggered: exportPicker.open()
        }
    ]

    header: ColumnLayout {
        Kirigami.InlineMessage {
            objectName: "favoritesError"
            Layout.fillWidth: true
            visible: page.favorites.error.length > 0
            text: page.favorites.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        QQC.TextField {
            id: favoriteSearch
            objectName: "favoriteSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("Search favorites by name or group")
            Accessible.name: placeholderText
            onTextChanged: page.favorites.setSearchText(text)
        }
    }

    FileDialog {
        id: importPicker
        title: qsTr("Import favorites")
        nameFilters: [qsTr("GPX files (*.gpx)")]
        onAccepted: page.favorites.importGpx(selectedFile)
    }

    FileDialog {
        id: exportPicker
        objectName: "exportFavoritesPicker"
        title: qsTr("Export favorites")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("GPX files (*.gpx)")]
        defaultSuffix: "gpx"
        onAccepted: page.favorites.exportGpx(selectedFile)
    }

    QQC.Dialog {
        id: confirmRemoval
        property int row: -1
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        title: qsTr("Remove favorite?")
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        onAccepted: page.favorites.remove(row)
    }

    QQC.Dialog {
        id: editFavorite
        objectName: "editFavoriteDialog"
        property int row: -1
        property var original
        property bool showError: false
        property string initialColor
        property string initialIcon
        property string initialShape
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Edit favorite")
        onOpened: favoriteName.forceActiveFocus()

        function edit(row: int) {
            const details = page.favorites.favoriteDetails(row)
            if (!details.editable)
                return
            editFavorite.row = row
            original = details
            favoriteName.text = details.name
            favoriteCategory.text = details.group
            favoriteDescription.text = details.description
            favoriteAddress.text = details.address
            favoriteColor.text = details.color || details.defaultColor
            favoriteIcon.text = details.icon || details.defaultIcon
            const shape = details.background || details.defaultBackground
            favoriteShape.model = editGroup.standardShapes
            if (favoriteShape.indexOfValue(shape) < 0)
                favoriteShape.model = editGroup.standardShapes.concat([{ label: shape, value: shape }])
            favoriteShape.currentIndex = favoriteShape.indexOfValue(shape)
            initialColor = favoriteColor.text
            initialIcon = favoriteIcon.text
            initialShape = shape
            showError = false
            open()
        }

        contentItem: QQC.ScrollView {
            objectName: "editFavoriteScroll"
            implicitHeight: Math.min(favoriteFields.implicitHeight, page.height * 0.65)
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                id: favoriteFields
                width: parent.width
                QQC.TextField {
                    id: favoriteName
                    objectName: "editFavoriteName"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Name")
                    Accessible.name: placeholderText
                }
                QQC.TextField {
                    id: favoriteCategory
                    Layout.fillWidth: true
                    placeholderText: qsTr("Group")
                    Accessible.name: placeholderText
                }
                QQC.TextField {
                    id: favoriteDescription
                    objectName: "editFavoriteDescription"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Description")
                    Accessible.name: placeholderText
                }
                QQC.TextField {
                    id: favoriteAddress
                    Layout.fillWidth: true
                    placeholderText: qsTr("Address")
                    Accessible.name: placeholderText
                }
                QQC.Label { text: qsTr("Color") }
                QQC.TextField {
                    id: favoriteColor
                    objectName: "editFavoriteColor"
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Color")
                }
                QQC.Label { text: qsTr("Icon") }
                QQC.TextField {
                    id: favoriteIcon
                    objectName: "editFavoriteIcon"
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Icon")
                }
                QQC.Label { text: qsTr("Shape") }
                QQC.ComboBox {
                    id: favoriteShape
                    objectName: "editFavoriteShape"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    Accessible.name: qsTr("Shape")
                    delegate: QQC.ItemDelegate {
                        required property var modelData
                        objectName: "editFavoriteShape-" + modelData.value
                        text: modelData.label
                        width: favoriteShape.width
                    }
                }
                QQC.Label {
                    Layout.fillWidth: true
                    visible: editFavorite.showError
                    text: page.favorites.error
                    wrapMode: Text.Wrap
                }
            }
        }
        footer: RowLayout {
            spacing: Kirigami.Units.smallSpacing
            Item { Layout.fillWidth: true }
            QQC.Button {
                text: qsTr("Cancel")
                onClicked: editFavorite.reject()
            }
            QQC.Button {
                objectName: "saveEditedFavorite"
                text: qsTr("Save")
                enabled: favoriteName.text.trim().length > 0
                onClicked: {
                    const appearance = {}
                    if (favoriteColor.text !== editFavorite.initialColor)
                        appearance.color = favoriteColor.text
                    if (favoriteIcon.text !== editFavorite.initialIcon)
                        appearance.icon = favoriteIcon.text
                    if (favoriteShape.currentValue !== editFavorite.initialShape)
                        appearance.background = favoriteShape.currentValue
                    if (page.favorites.editFavoriteAppearance(editFavorite.row, editFavorite.original,
                            favoriteName.text, favoriteCategory.text,
                            favoriteDescription.text, favoriteAddress.text, appearance))
                        editFavorite.close()
                    else
                        editFavorite.showError = true
                }
            }
        }
    }

    QQC.Dialog {
        id: moveFavorite
        objectName: "moveFavoriteDialog"
        property int row: -1
        property string group
        property var original
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Move favorite")
        standardButtons: QQC.Dialog.Cancel
        onOpened: {
            destination.currentIndex = page.favorites.groups.indexOf(group)
            destination.forceActiveFocus()
        }

        contentItem: ColumnLayout {
            QQC.ComboBox {
                id: destination
                objectName: "favoriteDestination"
                Layout.fillWidth: true
                model: page.favorites.groups
                displayText: currentText.length ? currentText : qsTr("Favorites")
                Accessible.name: qsTr("Destination group")
            }
            Kirigami.InlineMessage {
                objectName: "moveFavoriteError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: page.favorites.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "confirmFavoriteMove"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Move")
                onClicked: {
                    if (page.favorites.moveIfUnchanged(moveFavorite.row, moveFavorite.original, destination.currentText))
                        moveFavorite.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: editGroup
        objectName: "editFavoriteGroupDialog"
        property string group
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Edit favorites group")
        focus: true
        standardButtons: QQC.Dialog.Cancel
        onOpened: {
            groupName.text = group
            groupColor.text = String(page.favorites.groupColor(group))
            groupIcon.text = page.favorites.groupIcon(group)
            const shape = page.favorites.groupBackground(group)
            shapes.model = standardShapes
            if (shapes.indexOfValue(shape) < 0)
                shapes.model = standardShapes.concat([{ label: shape, value: shape }])
            shapes.currentIndex = shapes.indexOfValue(shape)
            groupVisible.checked = page.favorites.groupVisible(group)
            recolor.checked = false
        }

        readonly property var standardShapes: [
            { label: qsTr("Circle"), value: "circle" },
            { label: qsTr("Square"), value: "square" },
            { label: qsTr("Octagon"), value: "octagon" },
            { label: qsTr("Comment"), value: "comment" }
        ]

        contentItem: ColumnLayout {
            QQC.Label { text: qsTr("Group name") }
            QQC.TextField {
                id: groupName
                objectName: "favoriteGroupName"
                Layout.fillWidth: true
                placeholderText: qsTr("Favorites")
                Accessible.name: qsTr("Group name")
            }
            QQC.Label { text: qsTr("Default color") }
            QQC.TextField {
                id: groupColor
                objectName: "favoriteGroupColor"
                Layout.fillWidth: true
                Accessible.name: qsTr("Default color")
            }
            QQC.Label { text: qsTr("Default icon") }
            QQC.TextField {
                id: groupIcon
                objectName: "favoriteGroupIcon"
                Layout.fillWidth: true
                placeholderText: qsTr("Original icon")
                Accessible.name: qsTr("Default icon")
            }
            QQC.Label { text: qsTr("Default shape") }
            QQC.ComboBox {
                id: shapes
                objectName: "favoriteGroupShape"
                Layout.fillWidth: true
                model: editGroup.standardShapes
                textRole: "label"
                valueRole: "value"
                Accessible.name: qsTr("Default shape")
            }
            QQC.CheckBox {
                id: recolor
                objectName: "recolorFavorites"
                text: qsTr("Apply appearance to existing favorites")
            }
            QQC.Switch {
                id: groupVisible
                objectName: "favoriteGroupVisible"
                text: qsTr("Show on map")
            }
            Kirigami.InlineMessage {
                objectName: "favoriteGroupError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: page.favorites.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.Button {
                    objectName: "deleteFavoriteGroup"
                    text: qsTr("Delete group…")
                    onClicked: {
                        deleteGroup.group = editGroup.group
                        deleteGroup.count = page.favorites.removableGroupCount(editGroup.group)
                        deleteGroup.open()
                    }
                }
                Item { Layout.fillWidth: true }
                QQC.Button {
                    objectName: "saveFavoriteGroup"
                    text: qsTr("Save")
                    onClicked: {
                        if (page.favorites.editGroupAppearance(editGroup.group, groupName.text, groupColor.text,
                                                               groupIcon.text, shapes.currentValue,
                                                               groupVisible.checked, recolor.checked))
                            editGroup.close()
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: deleteGroup
        objectName: "deleteFavoriteGroupDialog"
        property string group
        property int count
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Delete favorites group?")
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: deleteGroup.count > 0
                      ? qsTr("Remove %n favorite(s) from “%1”?", "", deleteGroup.count)
                          .arg(deleteGroup.group || qsTr("Favorites"))
                      : qsTr("Delete “%1”?").arg(deleteGroup.group || qsTr("Favorites"))
            }
            Kirigami.InlineMessage {
                objectName: "deleteFavoriteGroupError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: page.favorites.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelDeleteFavoriteGroup"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
                onClicked: deleteGroup.close()
            }
            QQC.Button {
                objectName: "confirmDeleteFavoriteGroup"
                text: qsTr("Delete")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                onClicked: {
                    if (page.favorites.removeGroup(deleteGroup.group)) {
                        editGroup.close()
                        deleteGroup.close()
                    }
                }
            }
        }
    }

    QQC.Menu {
        id: routeMenu
        objectName: "favoriteRouteMenu"
        property point location

        QQC.MenuItem {
            objectName: "favoriteRouteStart"
            text: qsTr("Directions from")
            onTriggered: page.routeTargetRequested(routeMenu.location, "start")
        }
        QQC.MenuItem {
            objectName: "favoriteRouteDestination"
            text: qsTr("Directions to")
            onTriggered: page.routeTargetRequested(routeMenu.location, "destination")
        }
        QQC.MenuItem {
            objectName: "favoriteRouteIntermediate"
            text: qsTr("Add route stop")
            visible: page.routeStopsAvailable
            onTriggered: page.routeTargetRequested(routeMenu.location, "intermediate")
        }
    }

    ListView {
        id: places
        objectName: "favoriteList"
        model: page.favorites.grouped
        clip: true
        section.property: "groupSection"
        section.delegate: QQC.ItemDelegate {
            required property string section
            readonly property string group: section.slice(1)
            objectName: "favoriteGroupHeading"
            width: places.width
            highlighted: true
            focusPolicy: Qt.StrongFocus
            text: group.length ? group : qsTr("Favorites")
            icon.name: "folder"
            Accessible.role: Accessible.Button
            Accessible.name: text
            Accessible.description: qsTr("Edit favorites group")
            onClicked: {
                editGroup.group = group
                editGroup.open()
            }
        }

        delegate: QQC.ItemDelegate {
            id: entry
            required property int sourceRow
            required property string name
            required property string group
            required property point location
            required property bool editable
            objectName: "favoriteEntry"

            width: ListView.view.width
            text: name
            rightPadding: actions.width + Kirigami.Units.largeSpacing
            onClicked: page.placeChosen(location, name, group, page.favorites.favoriteDetails(sourceRow).address ?? "")

            Row {
                id: actions
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                QQC.ToolButton {
                    id: routeActions
                    objectName: "favoriteRouteActions"
                    Accessible.name: qsTr("Navigation options for %1").arg(entry.name)
                    icon.name: "map-globe"
                    onClicked: {
                        routeMenu.location = entry.location
                        const position = routeActions.mapToItem(page, routeActions.width, routeActions.height)
                        routeMenu.popup(page, position.x - routeMenu.width, position.y)
                    }
                }
                QQC.ToolButton {
                    objectName: "editFavorite"
                    visible: entry.editable
                    Accessible.name: qsTr("Edit %1").arg(entry.name)
                    icon.name: "document-edit"
                    onClicked: editFavorite.edit(entry.sourceRow)
                }
                QQC.ToolButton {
                    objectName: "moveFavorite"
                    visible: page.favorites.groups.length > 1
                    Accessible.name: qsTr("Move %1").arg(entry.name)
                    icon.name: "folder-move"
                    onClicked: {
                        moveFavorite.row = entry.sourceRow
                        moveFavorite.group = entry.group
                        moveFavorite.original = page.favorites.favoriteDetails(entry.sourceRow)
                        moveFavorite.open()
                    }
                }
                QQC.ToolButton {
                    Accessible.name: qsTr("Remove %1").arg(entry.name)
                    icon.name: "edit-delete"
                    onClicked: {
                        confirmRemoval.row = entry.sourceRow
                        confirmRemoval.open()
                    }
                }
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, implicitWidth)
            visible: places.count === 0
            text: qsTr("No favorites")
            explanation: qsTr("Press and hold a location on the map to add a favorite.")
        }
    }
}

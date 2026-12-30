pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: groupManager
    objectName: "favoriteGroupManager"
    required property Favorites favorites
    required property bool compact
    required property real availableWidth
    readonly property var standardShapes: [
        { label: qsTranslate("FavoritesPage", "Circle"), value: "circle" },
        { label: qsTranslate("FavoritesPage", "Square"), value: "square" },
        { label: qsTranslate("FavoritesPage", "Octagon"), value: "octagon" },
        { label: qsTranslate("FavoritesPage", "Comment"), value: "comment" }
    ]
    implicitWidth: 0
    implicitHeight: 0

    function openFor(name: string) {
        groupActions.openFor(name)
    }

    function editFor(name: string) {
        editGroup.group = name
        editGroup.open()
    }

    QQC.Dialog {
        id: groupActions
        objectName: "favoriteGroupActions"
        property string group
        property bool showError: false
        property bool currentVisibility: true
        readonly property string groupTitle: group || qsTranslate("FavoritesPage", "Favorites")
        property int count

        parent: QQC.Overlay.overlay
        x: 0
        y: parent.height - height
        width: parent.width
        height: Math.min(implicitHeight, parent.height - Kirigami.Units.gridUnit * 2)
        margins: 0
        padding: 0
        title: groupTitle
        modal: true
        focus: true
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        onOpened: {
            groupActionScroll.contentItem.contentY = 0
            showError = false
        }

        header: RowLayout {
            spacing: Kirigami.Units.gridUnit
            Kirigami.Icon {
                Layout.leftMargin: Kirigami.Units.largeSpacing * 2
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
                source: "folder"
                isMask: true
                color: favorites.groupColor(groupActions.group)
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: Kirigami.Units.largeSpacing
                Layout.bottomMargin: Kirigami.Units.largeSpacing
                Layout.rightMargin: Kirigami.Units.largeSpacing * 2
                spacing: 0
                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 2
                    text: groupActions.groupTitle
                    elide: Text.ElideRight
                }
                QQC.Label {
                    objectName: "favoriteGroupCount"
                    Layout.fillWidth: true
                    text: groupActions.count === 1
                          ? qsTranslate("FavoritesPage", "1 favorite")
                          : qsTranslate("FavoritesPage", "%Ln favorites", "", groupActions.count)
                    color: Kirigami.Theme.disabledTextColor
                }
            }
        }

        component FolderAction: QQC.ItemDelegate {
            Layout.fillWidth: true
            focusPolicy: Qt.StrongFocus
            implicitHeight: Kirigami.Units.gridUnit * 3
            leftPadding: Kirigami.Units.largeSpacing * 2
            rightPadding: leftPadding
            spacing: Kirigami.Units.gridUnit
            icon.width: Kirigami.Units.iconSizes.smallMedium
            icon.height: icon.width
        }

        contentItem: QQC.ScrollView {
            id: groupActionScroll
            implicitHeight: groupActionRows.implicitHeight
            contentWidth: availableWidth
            contentHeight: groupActionRows.implicitHeight
            QQC.ScrollBar.horizontal.policy: QQC.ScrollBar.AlwaysOff
            clip: true

            ColumnLayout {
                id: groupActionRows
                width: groupActionScroll.availableWidth
                spacing: 0

                Kirigami.Separator { Layout.fillWidth: true }
                ContrastSwitchDelegate {
                    id: visibilityToggle
                    objectName: "favoriteGroupShowOnMap"
                    Layout.fillWidth: true
                    implicitHeight: Kirigami.Units.gridUnit * 3
                    leftPadding: Kirigami.Units.largeSpacing * 2
                    rightPadding: leftPadding
                    spacing: Kirigami.Units.gridUnit
                    icon.name: "map-globe"
                    icon.width: Kirigami.Units.iconSizes.smallMedium
                    icon.height: icon.width
                    text: qsTranslate("FavoritesPage", "Show on map")
                    checked: groupActions.currentVisibility
                    onToggled: {
                        const name = groupActions.group
                        groupActions.showError = !favorites.editGroup(name, name,
                            favorites.groupColor(name).toString(), checked, false)
                        if (groupActions.showError)
                            checked = Qt.binding(() => groupActions.currentVisibility)
                    }
                }
                Kirigami.Separator { Layout.fillWidth: true }
                FolderAction {
                    objectName: "renameFavoriteGroupAction"
                    text: qsTranslate("FavoritesPage", "Rename")
                    icon.name: "document-edit"
                    onClicked: renameGroup.open()
                }
                FolderAction {
                    objectName: "editFavoriteGroupAppearanceAction"
                    text: qsTranslate("FavoritesPage", "Change default appearance")
                    icon.name: "preferences-desktop-color"
                    onClicked: {
                        editGroup.group = groupActions.group
                        groupActions.close()
                        editGroup.open()
                    }
                }
                Kirigami.Separator { Layout.fillWidth: true }
                FolderAction {
                    objectName: "deleteFavoriteGroupAction"
                    text: qsTranslate("FavoritesPage", "Delete")
                    icon.name: "edit-delete"
                    icon.color: Kirigami.Theme.negativeTextColor
                    palette.text: Kirigami.Theme.negativeTextColor
                    onClicked: deleteGroup.openFor(groupActions.group)
                }
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    type: Kirigami.MessageType.Error
                    visible: groupActions.showError
                    text: favorites.error
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }
        }

        function refresh() {
            count = favorites.removableGroupCount(group)
            currentVisibility = favorites.groupVisible(group)
        }
        function openFor(name: string) {
            group = name
            refresh()
            open()
        }
        Connections {
            target: favorites
            enabled: groupActions.visible
            function onLocationsChanged() {
                groupActions.refresh()
            }
        }

        footer: Item {
            implicitHeight: cancelActions.implicitHeight + 2 * Kirigami.Units.largeSpacing
            QQC.Button {
                id: cancelActions
                objectName: "cancelFavoriteGroupActions"
                anchors {
                    verticalCenter: parent.verticalCenter
                    left: parent.left
                    right: parent.right
                    margins: Kirigami.Units.largeSpacing * 2
                }
                text: qsTranslate("FavoritesPage", "Cancel")
                onClicked: groupActions.reject()
            }
        }
    }

    QQC.Dialog {
        id: renameGroup
        objectName: "renameFavoriteGroupDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(groupManager.availableWidth - 4 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        title: qsTranslate("FavoritesPage", "Rename folder")
        modal: true
        onOpened: {
            folderName.text = groupActions.group
            groupRenameError.visible = false
            folderName.forceActiveFocus()
            folderName.selectAll()
        }

        function save() {
            const name = groupActions.group
            if (favorites.editGroup(name, folderName.text, favorites.groupColor(name).toString(),
                                         favorites.groupVisible(name), false)) {
                close()
                groupActions.close()
            } else {
                groupRenameError.visible = true
            }
        }

        contentItem: ColumnLayout {
            QQC.TextField {
                id: folderName
                objectName: "renameFavoriteGroupName"
                Layout.fillWidth: true
                placeholderText: qsTranslate("FavoritesPage", "Favorites")
                Accessible.name: qsTranslate("FavoritesPage", "Group name")
                onAccepted: renameGroup.save()
            }
            Kirigami.InlineMessage {
                id: groupRenameError
                Layout.fillWidth: true
                visible: false
                type: Kirigami.MessageType.Error
                text: favorites.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
        footer: RowLayout {
            QQC.Button {
                text: qsTranslate("FavoritesPage", "Cancel")
                flat: true
                onClicked: renameGroup.reject()
            }
            Item { Layout.fillWidth: true }
            QQC.Button {
                objectName: "confirmRenameFavoriteGroup"
                text: qsTranslate("FavoritesPage", "Save")
                flat: true
                onClicked: renameGroup.save()
            }
        }
    }

    QQC.Dialog {
        id: editGroup
        objectName: "editFavoriteGroupDialog"
        property string group
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(groupManager.availableWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(implicitHeight, Math.max(0, (QQC.Overlay.overlay?.height ?? implicitHeight)
                                                   - Math.max(0, topMargin) - Math.max(0, bottomMargin)))
        modal: true
        title: qsTranslate("FavoritesPage", "Edit favorites group")
        focus: true
        standardButtons: QQC.Dialog.Cancel
        onOpened: {
            groupName.text = group
            groupColor.text = String(favorites.groupColor(group))
            groupIcon.text = favorites.groupIcon(group)
            const shape = favorites.groupBackground(group)
            shapes.model = standardShapes
            if (shapes.indexOfValue(shape) < 0)
                shapes.model = standardShapes.concat([{ label: shape, value: shape }])
            shapes.currentIndex = shapes.indexOfValue(shape)
            groupVisible.checked = favorites.groupVisible(group)
            recolor.checked = false
        }

        contentItem: Flickable {
            id: groupAppearanceScroll
            objectName: "favoriteGroupAppearanceScroll"
            implicitHeight: groupAppearanceFields.implicitHeight
            contentWidth: width
            contentHeight: groupAppearanceFields.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            QQC.ScrollBar.vertical: QQC.ScrollBar {}

            function reveal(item: Item) {
                const top = item.mapToItem(groupAppearanceFields, 0, 0).y
                contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height),
                                                Math.max(top + item.height - height, Math.min(contentY, top))))
            }

            ColumnLayout {
            id: groupAppearanceFields
            width: groupAppearanceScroll.width
            QQC.Label { text: qsTranslate("FavoritesPage", "Group name") }
            QQC.TextField {
                id: groupName
                objectName: "favoriteGroupName"
                Layout.fillWidth: true
                placeholderText: qsTranslate("FavoritesPage", "Favorites")
                Accessible.name: qsTranslate("FavoritesPage", "Group name")
                onActiveFocusChanged: if (activeFocus) groupAppearanceScroll.reveal(groupName)
            }
            QQC.Label { text: qsTranslate("FavoritesPage", "Default color") }
            QQC.TextField {
                id: groupColor
                objectName: "favoriteGroupColor"
                Layout.fillWidth: true
                Accessible.name: qsTranslate("FavoritesPage", "Default color")
                onActiveFocusChanged: if (activeFocus) groupAppearanceScroll.reveal(groupColor)
            }
            QQC.Label { text: qsTranslate("FavoritesPage", "Default icon") }
            QQC.TextField {
                id: groupIcon
                objectName: "favoriteGroupIcon"
                Layout.fillWidth: true
                placeholderText: qsTranslate("FavoritesPage", "Original icon")
                Accessible.name: qsTranslate("FavoritesPage", "Default icon")
                onActiveFocusChanged: if (activeFocus) groupAppearanceScroll.reveal(groupIcon)
            }
            QQC.Label { text: qsTranslate("FavoritesPage", "Default shape") }
            QQC.ComboBox {
                id: shapes
                objectName: "favoriteGroupShape"
                Layout.fillWidth: true
                model: groupManager.standardShapes
                textRole: "label"
                valueRole: "value"
                Accessible.name: qsTranslate("FavoritesPage", "Default shape")
                onActiveFocusChanged: if (activeFocus) groupAppearanceScroll.reveal(shapes)
            }
            QQC.CheckBox {
                id: recolor
                objectName: "recolorFavorites"
                text: qsTranslate("FavoritesPage", "Apply appearance to existing favorites")
                onActiveFocusChanged: if (activeFocus) groupAppearanceScroll.reveal(recolor)
            }
            QQC.Switch {
                id: groupVisible
                objectName: "favoriteGroupVisible"
                text: qsTranslate("FavoritesPage", "Show on map")
                onActiveFocusChanged: if (activeFocus) groupAppearanceScroll.reveal(groupVisible)
            }
            Kirigami.InlineMessage {
                objectName: "favoriteGroupError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: favorites.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.Button {
                    id: deleteGroupButton
                    objectName: "deleteFavoriteGroup"
                    text: qsTranslate("FavoritesPage", "Delete group…")
                    onActiveFocusChanged: if (activeFocus) groupAppearanceScroll.reveal(deleteGroupButton)
                    onClicked: deleteGroup.openFor(editGroup.group)
                }
                Item { Layout.fillWidth: true }
                QQC.Button {
                    id: saveGroupButton
                    objectName: "saveFavoriteGroup"
                    text: qsTranslate("FavoritesPage", "Save")
                    onActiveFocusChanged: if (activeFocus) groupAppearanceScroll.reveal(saveGroupButton)
                    onClicked: {
                        if (favorites.editGroupAppearance(editGroup.group, groupName.text, groupColor.text,
                                                               groupIcon.text, shapes.currentValue,
                                                               groupVisible.checked, recolor.checked))
                            editGroup.close()
                    }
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
        width: Math.min(groupManager.availableWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: compact ? qsTranslate("FavoritesPage", "Delete folder") : qsTranslate("FavoritesPage", "Delete favorites group?")
        function openFor(name: string) {
            group = name
            count = favorites.removableGroupCount(name)
            open()
        }
        contentItem: ColumnLayout {
            QQC.Label {
                objectName: "deleteFavoriteGroupPrompt"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: {
                    const name = deleteGroup.group || qsTranslate("FavoritesPage", "Favorites")
                    if (deleteGroup.count === 0)
                        return qsTranslate("FavoritesPage", "Delete “%1”?").arg(name)
                    if (deleteGroup.count === 1)
                        return qsTranslate("FavoritesPage", "Remove 1 favorite from “%1”?").arg(name)
                    return qsTranslate("FavoritesPage", "Remove %Ln favorites from “%1”?", "", deleteGroup.count).arg(name)
                }
            }
            Kirigami.InlineMessage {
                objectName: "deleteFavoriteGroupError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: favorites.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelDeleteFavoriteGroup"
                text: qsTranslate("FavoritesPage", "Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
                onClicked: deleteGroup.close()
            }
            QQC.Button {
                objectName: "confirmDeleteFavoriteGroup"
                text: qsTranslate("FavoritesPage", "Delete")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                onClicked: {
                    if (favorites.removeGroup(deleteGroup.group)) {
                        editGroup.close()
                        groupActions.close()
                        deleteGroup.close()
                    }
                }
            }
        }
    }

}

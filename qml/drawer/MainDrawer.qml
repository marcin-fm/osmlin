pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigami.primitives as Primitives

Kirigami.GlobalDrawer {
    id: drawer
    required property var profiles
    required property var routingProfiles
    required property var compactActions
    required property var desktopActions
    required property Item menuAnchor
    required property var bundledIconForAction
    signal profilesRequested()
    signal configureProfileRequested()
    signal displayLanguageRequested()
    objectName: "mainDrawer"
    property bool choosingProfile: false
    property bool openDisplayLanguageAfterClose: false
    readonly property color foreground: Kirigami.Theme.textColor
    readonly property color actionIconColor: drawerHeader.darkTheme ? "#a8a8a8" : "#606060"
    readonly property var activeProfile: drawer.profiles?.profiles.find(profile => profile.id === drawer.profiles.active)
    readonly property var availableProfiles: drawer.profiles?.profiles.filter(profile => profile.available) ?? []
    title: drawer.activeProfile?.label ?? qsTranslate("Main", "App profiles")
    titleIcon: drawer.activeProfile?.icon ?? ""
    modal: true
    width: Math.min(280, parent ? parent.width * 0.8 : 280)
    actions: choosingProfile || !isMenu ? [] : [desktopProfileAction].concat(desktopActions)
    onOpened: contentItem.forceActiveFocus()
    onClosed: {
        choosingProfile = false
        if (openDisplayLanguageAfterClose) {
            openDisplayLanguageAfterClose = false
            drawer.displayLanguageRequested()
        }
    }
    header: Rectangle {
        id: drawerHeader
        readonly property bool darkTheme: {
            const bg = Kirigami.Theme.backgroundColor
            return 0.2126 * bg.r + 0.7152 * bg.g + 0.0722 * bg.b < 0.5
        }
        color: drawer.isMenu ? (darkTheme ? "#1f2c41" : "#deebff")
                                        : (darkTheme ? "#1e1f20" : "#ffffff")
        implicitHeight: drawerHeaderLayout.implicitHeight
        readonly property var activeProfile: drawer.activeProfile
        Rectangle {
            objectName: "drawerHeaderTint"
            anchors.fill: parent
            visible: !drawer.isMenu
            color: drawerHeader.activeProfile?.color ?? "#237bff"
            opacity: 0.15
        }
        function subtitleForProfile(profile) {
            if (!profile)
                return ""
            const fallback = profile.custom ? qsTranslate("Main", "User profile") : qsTranslate("Main", "OsmAnd profile")
            const profileId = profile.custom ? (profile.subtitleRoutingProfile ?? "") : profile.id
            if (profileId === "default" && !profile.custom)
                return fallback
            if (profileId === "pedestrian")
                return qsTranslate("Main", "Type: %1").arg(qsTranslate("Main", "On foot"))
            if (profileId === "ski")
                return qsTranslate("Main", "Type: %1").arg(qsTranslate("Main", "Ski"))
            if (profileId === "aircraft")
                return qsTranslate("Main", "Type: %1").arg(qsTranslate("Main", "Straight line"))
            if (profile.custom && ["truck", "motorcycle"].includes(profileId)
                    && !profile.subtitleDerivedProfile)
                return fallback
            if (!["car", "bicycle", "public_transport", "boat", "moped", "train", "horse", "truck", "motorcycle"].includes(profileId))
                return fallback
            const routing = drawer.routingProfiles.find(entry => entry.id === profileId)
            return routing ? qsTranslate("Main", "Type: %1").arg(routing.name) : fallback
        }
        ColumnLayout {
        id: drawerHeaderLayout
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 0
        QQC.ItemDelegate {
            id: drawerProfileSwitch
            background: Rectangle {
                color: drawerProfileSwitch.down ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"
            }
            objectName: "drawerProfileSwitch"
            Layout.fillWidth: true
            enabled: !drawer.isMenu && drawer.profiles !== null
            Accessible.name: drawer.title
            Accessible.description: qsTranslate("Main", "Switch profile")
            onClicked: drawer.choosingProfile = !drawer.choosingProfile
            contentItem: RowLayout {
                spacing: 12
                Item {
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    Rectangle {
                        objectName: "drawerProfileIconBacking"
                        anchors.fill: parent
                        anchors.margins: 1
                        radius: width / 2
                        visible: !drawer.isMenu && !!drawerHeader.activeProfile
                        color: drawerHeader.darkTheme ? "#1e1f20" : "#ffffff"
                    }
                    Kirigami.Icon {
                        objectName: "drawerProfileIcon"
                        anchors.centerIn: parent
                        width: drawer.isMenu ? 40 : 24
                        height: width
                        source: drawer.titleIcon
                        isMask: true
                        color: drawerHeader.activeProfile?.color ?? Kirigami.Theme.textColor
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    QQC.Label {
                        objectName: "drawerProfileName"
                        Layout.fillWidth: true
                        text: drawer.title
                        font.bold: true
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    QQC.Label {
                        objectName: "drawerHeaderProfileSubtitle"
                        Layout.fillWidth: true
                        text: drawer.header.subtitleForProfile(drawer.header.activeProfile)
                        visible: text.length > 0
                        opacity: 0.7
                        wrapMode: Text.Wrap
                    }
                }
                Kirigami.Icon {
                    objectName: "drawerProfileChevron"
                    visible: drawer.profiles !== null && !drawer.isMenu
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 16
                    source: Qt.resolvedUrl("drawer-chevron.svg")
                    rotation: drawer.choosingProfile ? 180 : 0
                    isMask: true
                    color: drawer.foreground
                }
            }
        }
        QQC.ItemDelegate {
            id: drawerConfigure
            background: Rectangle {
                color: drawerConfigure.down ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"
            }
            objectName: "drawerConfigureProfile"
            Layout.fillWidth: true
            visible: !drawer.isMenu && drawer.profiles !== null
            text: qsTranslate("Main", "Configure profile")
            contentItem: QQC.Label {
                text: drawerConfigure.text
                wrapMode: Text.Wrap
                color: drawerHeader.darkTheme ? "#e68c14" : "#237bff"
                verticalAlignment: Text.AlignVCenter
            }
            leftPadding: 60
            rightPadding: 12
            Accessible.name: text
            onClicked: {
                drawer.close()
                drawer.configureProfileRequested()
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 2
            visible: !drawer.isMenu && drawer.profiles !== null
            color: drawerHeader.activeProfile?.color ?? Kirigami.Theme.highlightColor
        }
        }
    }
    topContent: [
        Repeater {
            model: drawer.choosingProfile ? drawer.availableProfiles : []
            delegate: QQC.ItemDelegate {
                id: profileRow
                required property var modelData
                readonly property bool darkTheme: {
                    const bg = Kirigami.Theme.backgroundColor
                    return 0.2126 * bg.r + 0.7152 * bg.g + 0.0722 * bg.b < 0.5
                }
                readonly property url profileIconSource: modelData.icon
                readonly property string profileSubtitle: drawer.header.subtitleForProfile(modelData)
                objectName: "drawerProfile-" + modelData.id
                Layout.fillWidth: true
                implicitHeight: Math.max(66, implicitContentHeight + topPadding + bottomPadding)
                leftPadding: 16
                rightPadding: 16
                text: modelData.label
                highlighted: drawer.profiles.active === modelData.id
                background: Rectangle {
                    color: profileRow.down ? Qt.rgba(0.5, 0.5, 0.5, 0.15)
                        : profileRow.highlighted ? (profileRow.darkTheme ? "#1f2c41" : "#deebff")
                        : "transparent"
                }
                Accessible.name: text
                icon.source: profileIconSource
                icon.color: highlighted ? Kirigami.Theme.highlightedTextColor : modelData.color
                contentItem: RowLayout {
                    spacing: Kirigami.Units.largeSpacing
                    Kirigami.Icon {
                        Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                        Layout.preferredHeight: Layout.preferredWidth
                        isMask: true
                        source: profileRow.profileIconSource
                        color: profileRow.modelData.color
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        QQC.Label {
                            text: profileRow.text
                            color: Kirigami.Theme.textColor
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                        QQC.Label {
                            objectName: "drawerProfileSubtitle-" + profileRow.modelData.id
                            visible: text.length > 0
                            text: profileRow.profileSubtitle
                            color: Kirigami.Theme.textColor
                            opacity: 0.7
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                        }
                    }
                }
                onClicked: {
                    drawer.profiles.active = modelData.id
                    drawer.choosingProfile = false
                }
            }
        },
        QQC.ItemDelegate {
            id: drawerManage
            objectName: "drawerManageProfiles"
            Layout.fillWidth: true
            visible: drawer.choosingProfile
            text: qsTranslate("Main", "Manage")
            contentItem: QQC.Label {
                text: drawerManage.text
                leftPadding: Kirigami.Units.gridUnit * 3
                color: {
                    const bg = Kirigami.Theme.backgroundColor
                    return 0.2126 * bg.r + 0.7152 * bg.g + 0.0722 * bg.b < 0.5 ? "#e68c14" : "#237bff"
                }
                verticalAlignment: Text.AlignVCenter
            }
            Accessible.name: text
            onClicked: {
                drawer.close()
                drawer.profilesRequested()
            }
        },
        Repeater {
            id: compactDrawerRepeater
            model: !drawer.isMenu && !drawer.choosingProfile
                   ? drawer.compactActions : []
            delegate: QQC.ItemDelegate {
                id: compactDrawerAction
                required property var modelData
                required property int index
                readonly property var tAction: modelData
                readonly property url bundledIcon: drawer.bundledIconForAction(modelData)
                objectName: "compactDrawerAction-" + modelData.objectName
                Layout.fillWidth: true
                implicitHeight: Math.max(50, implicitContentHeight + topPadding + bottomPadding)
                visible: modelData.visible
                enabled: modelData.enabled
                text: modelData.text
                icon.name: modelData.icon.name
                icon.source: modelData.icon.source
                icon.color: modelData.icon.color
                checked: modelData.checked
                highlighted: checked
                contentItem: RowLayout {
                    spacing: 16
                    Kirigami.Icon {
                        objectName: compactDrawerAction.objectName + "-icon"
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        source: compactDrawerAction.bundledIcon.toString().length ? compactDrawerAction.bundledIcon
                                : compactDrawerAction.icon.source.toString().length ? compactDrawerAction.icon.source
                                : compactDrawerAction.icon.name
                        isMask: true
                        color: compactDrawerAction.enabled ? drawer.actionIconColor
                                                           : drawer.foreground
                    }
                    QQC.Label {
                        objectName: compactDrawerAction.objectName + "-label"
                        Layout.fillWidth: true
                        text: compactDrawerAction.text
                        color: compactDrawerAction.enabled ? compactDrawerAction.palette.buttonText
                                                           : drawer.foreground
                        wrapMode: Text.Wrap
                        opacity: compactDrawerAction.enabled ? 1 : 0.55
                    }
                }
                Accessible.name: Primitives.MnemonicData.plainTextLabel
                Primitives.MnemonicData.enabled: enabled && visible
                Primitives.MnemonicData.controlType: Primitives.MnemonicData.MenuItem
                Primitives.MnemonicData.label: text
                Accessible.onPressAction: {
                    if (enabled && visible)
                        clicked()
                }
                Shortcut {
                    sequence: compactDrawerAction.Primitives.MnemonicData.sequence
                    enabled: compactDrawerAction.enabled && compactDrawerAction.visible
                    onActivated: compactDrawerAction.clicked()
                }
                activeFocusOnTab: true
                onActiveFocusChanged: if (activeFocus) drawer.ensureVisible(compactDrawerAction)
                onClicked: {
                    modelData.trigger()
                    if (drawer.resetMenuOnTriggered)
                        drawer.resetMenu()
                }
                function focusAdjacent(direction) {
                    for (let i = index + direction; i >= 0 && i < compactDrawerRepeater.count; i += direction) {
                        const row = compactDrawerRepeater.itemAt(i)
                        if (row && row.visible && row.enabled) {
                            row.forceActiveFocus()
                            return
                        }
                    }
                    nextItemInFocusChain(direction > 0).forceActiveFocus()
                }
                Keys.onDownPressed: event => { focusAdjacent(1); event.accepted = true }
                Keys.onUpPressed: event => { focusAdjacent(-1); event.accepted = true }
                Keys.onReturnPressed: event => { clicked(); event.accepted = true }
                Keys.onEnterPressed: event => { clicked(); event.accepted = true }
                Keys.onSpacePressed: event => { clicked(); event.accepted = true }
            }
        }
    ]
    readonly property Kirigami.Action desktopProfileAction: Kirigami.Action {
        objectName: "desktopProfileAction"
        text: qsTranslate("Main", "Switch profile: %1").arg(drawer.title)
        enabled: drawer.profiles !== null
        onTriggered: drawer.desktopProfileMenu.open()
    }

    readonly property QQC.Menu desktopProfileMenu: QQC.Menu {
        id: profileMenu
        objectName: "desktopProfileMenu"
        parent: drawer.menuAnchor
        x: 0
        y: Kirigami.Units.gridUnit * 2
        Instantiator {
            model: drawer.availableProfiles
            delegate: QQC.MenuItem {
                required property var modelData
                objectName: "desktopProfile-" + modelData.id
                text: modelData.label
                checkable: true
                checked: drawer.profiles.active === modelData.id
                onTriggered: drawer.profiles.active = modelData.id
            }
            onObjectAdded: (index, object) => profileMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => profileMenu.removeItem(object)
        }
    }

    handleOpenIcon.name: ""
    handleOpenIcon.source: Qt.resolvedUrl(header.darkTheme ? "drawer-close-dark.svg" : "drawer-close-light.svg")
}

pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: navigation

    required property var pageStack
    required property bool compactLayout
    required property ApplicationProfiles profiles
    required property MapView mapView
    required property Window fileDialogWindow
    required property var orientationModes
    required property var routeOptionsPage
    required property var quickActionChoices
    required property var quickActionName
    required property var mapActionOptions
    required property var gpxSimulationPicker
    required property Tracks tracks
    required property TrackRecorder recorder
    required property BundledPlugins plugins
    required property AverageSpeed averageSpeed
    required property bool vehicleMetricsAvailable
    required property bool externalSensorsAvailable
    required property bool developmentAvailable
    required property bool recordingAvailable
    required property bool localBackupAvailable
    required property bool cloudAvailable
    required property bool storageAvailable
    property bool historyAvailable: false
    required property var languageAction
    required property var storageAction
    required property var placeBackupAction
    required property var cloudBackupAction
    signal notificationRequested(string message)
    signal historyRequested()

    readonly property alias settingsAction: settingsActionObject
    readonly property alias profilesAction: profilesActionObject
    readonly property alias screenAction: screenActionObject

    Kirigami.Action {
        id: screenActionObject
        objectName: "configureScreenAction"
        text: qsTr("Configure screen")
        icon.name: "configure"
        onTriggered: navigation.pageStack.push(configureScreenPage)
    }

    Kirigami.Action {
        id: settingsActionObject
        objectName: "settingsAction"
        text: qsTr("Settings")
        icon.name: "configure"
        onTriggered: navigation.pageStack.push(settingsLandingPage)
    }

    Kirigami.Action {
        id: profilesActionObject
        objectName: "profilesAction"
        text: qsTr("App profiles")
        icon.name: "preferences-system"
        visible: navigation.profiles !== null
        onTriggered: navigation.openProfiles(false)
    }

    function popPage(): void {
        pageStack.pop()
    }

    function openProfiles(configureOnly: bool): void {
        pageStack.push(profilesPage, {configureOnly})
    }

    function openQuickActions(showActions: bool): void {
        pageStack.push(quickActionsPage, {showActions})
    }

    Component {
        id: settingsLandingPage
        SettingsLandingPage {
            activeProfile: navigation.profiles?.profiles.find(
                                profile => profile.id === navigation.profiles.active)
            profiles: navigation.profiles
            localBackupAvailable: navigation.localBackupAvailable
            cloudAvailable: navigation.cloudAvailable
            onCloseRequested: navigation.popPage()
            onGlobalRequested: navigation.pageStack.push(globalPreferencesPage)
            onConfigureRequested: navigation.openProfiles(true)
            onEditProfileRequested: profileId => {
                if (navigation.profiles.profiles.some(profile => profile.id === profileId))
                    navigation.pageStack.push(profileHub, {profileId})
            }
            onImportRequested: profileBackupDialogs.openImport()
            onExportRequested: profileBackupDialogs.openExport()
            onLocalBackupRequested: navigation.placeBackupAction.trigger()
            onCloudRequested: navigation.cloudBackupAction.trigger()
        }
    }

    Component {
        id: profileHub
        ProfileTargetPage {
            profiles: navigation.profiles
            onCloseRequested: navigation.popPage()
            onGeneralRequested: profileId => navigation.pageStack.push(profileGeneral, {profileId})
        }
    }

    Component {
        id: profileGeneral
        ProfileTargetGeneralPage {
            profiles: navigation.profiles
            onCloseRequested: navigation.popPage()
        }
    }

    Component {
        id: globalPreferencesPage
        GlobalPreferencesPage {
            profiles: navigation.profiles
            storageAvailable: navigation.storageAvailable
            historyAvailable: navigation.historyAvailable
            onCloseRequested: navigation.popPage()
            onLanguageRequested: navigation.languageAction.trigger()
            onStorageRequested: navigation.storageAction.trigger()
            onHistoryRequested: navigation.historyRequested()
        }
    }

    Component {
        id: profilesPage
        ProfilesPage {
            profiles: navigation.profiles
            mapView: navigation.mapView
            compactLayout: navigation.compactLayout
            orientationModes: navigation.orientationModes
            onCloseRequested: navigation.popPage()
            onConfigureWidgetsRequested: navigation.pageStack.push(widgetsPage)
            onConfigureQuickActionsRequested: navigation.pageStack.push(quickActionsPage)
            onRoutingOptionsRequested: navigation.pageStack.push(navigation.routeOptionsPage)
            onCoordinateFormatsRequested: navigation.pageStack.push(coordinateFormatsPage)
            onScreenControlRequested: durations =>
                navigation.pageStack.push(screenControlPage, {durations})
            onImportProfilesRequested: profileBackupDialogs.openImport()
            onExportProfileRequested: profileBackupDialogs.openExport()
        }
    }

    Component {
        id: screenControlPage
        ScreenControlPage {
            profiles: navigation.profiles
            onCloseRequested: navigation.popPage()
        }
    }

    ProfileBackupDialogs {
        id: profileBackupDialogs
        profiles: navigation.profiles
        fileDialogWindow: navigation.fileDialogWindow
        onNotificationRequested: message => navigation.notificationRequested(message)
    }

    Component {
        id: coordinateFormatsPage
        CoordinateFormatsPage {
            profiles: navigation.profiles
            example: navigation.mapView.center
            onCloseRequested: navigation.popPage()
        }
    }

    Component {
        id: quickActionsPage
        QuickActionsPage {
            profiles: navigation.profiles
            tracks: navigation.tracks
            recorder: navigation.recorder
            plugins: navigation.plugins
            quickActionChoices: navigation.quickActionChoices
            quickActionName: navigation.quickActionName
            mapActionOptions: id => navigation.mapActionOptions(id)
            onCloseRequested: navigation.popPage()
            onChooseSimulationTrackRequested:
                navigation.gpxSimulationPicker.openSettingsPicker()
        }
    }

    Component {
        id: configureScreenPage
        ConfigureScreenPage {
            profiles: navigation.profiles
            mapView: navigation.mapView
            onCloseRequested: navigation.popPage()
            onWidgetsRequested: navigation.pageStack.push(widgetsPage)
            onPanelRequested: panel => navigation.pageStack.push(widgetPanelPage, {
                initialPanel: panel,
                layout: navigation.mapView.width > navigation.mapView.height ? "landscape" : "portrait"
            })
            onQuickActionsRequested: navigation.pageStack.push(quickActionsPage)
        }
    }

    Component {
        id: widgetPanelPage
        WidgetPanelPage {
            profiles: navigation.profiles
            averageSpeed: navigation.averageSpeed
            vehicleMetricsAvailable: navigation.vehicleMetricsAvailable
            externalSensorsAvailable: navigation.externalSensorsAvailable
            developmentAvailable: navigation.developmentAvailable
            recordingAvailable: navigation.recordingAvailable
            onCloseRequested: navigation.popPage()
        }
    }

    Component {
        id: widgetsPage
        WidgetsPage {
            profiles: navigation.profiles
            averageSpeed: navigation.averageSpeed
            compactLayout: navigation.compactLayout
            vehicleMetricsAvailable: navigation.vehicleMetricsAvailable
            externalSensorsAvailable: navigation.externalSensorsAvailable
            developmentAvailable: navigation.developmentAvailable
            recordingAvailable: navigation.recordingAvailable
            onCloseRequested: navigation.popPage()
        }
    }
}

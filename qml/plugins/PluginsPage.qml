pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "pluginsPage"

    required property BundledPlugins plugins
    property PluginPackages pluginPackages
    signal closeRequested

    title: qsTr("Plugins")
    actions: Kirigami.Action {
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    FileDialog {
        id: importPicker
        objectName: "importPluginPackagePicker"
        title: qsTr("Choose an OsmAnd plugin package")
        nameFilters: [qsTr("OsmAnd packages (*.osf)")]
        onAccepted: page.pluginPackages.importPackage(selectedFile)
    }

    FileDialog {
        id: exportPicker
        property string key
        title: qsTr("Export OsmAnd plugin package")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "osf"
        nameFilters: [qsTr("OsmAnd packages (*.osf)")]
        onAccepted: page.pluginPackages.exportPackage(key, selectedFile)
    }

    FileDialog {
        id: updatePicker
        objectName: "updatePluginPackagePicker"
        property string key
        title: qsTr("Choose an updated plugin package")
        nameFilters: [qsTr("OsmAnd packages (*.osf)")]
        onAccepted: page.pluginPackages.updatePackage(key, selectedFile)
    }

    QQC.Dialog {
        id: removeDialog
        property string key
        property string packageName
        objectName: "removePluginPackageDialog"
        title: qsTr("Remove stored package?")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: page.pluginPackages.removePackage(key)
        contentItem: QQC.Label {
            text: removeDialog.packageName
            wrapMode: Text.Wrap
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Repeater {
            model: page.plugins.catalog

            delegate: RowLayout {
                id: row
                required property var modelData

                Layout.fillWidth: true

                Kirigami.Icon {
                    objectName: "plugin-icon-" + row.modelData.id
                    source: row.modelData.listIcon ? Qt.resolvedUrl(row.modelData.listIcon) : row.modelData.icon
                    isMask: !!row.modelData.listIcon
                    color: Kirigami.Theme.textColor
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC.Label {
                        Layout.fillWidth: true
                        text: row.modelData.name
                        wrapMode: Text.Wrap
                        font.bold: true
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        text: row.modelData.description
                        wrapMode: Text.Wrap
                    }
                }
                QQC.Switch {
                    objectName: "plugin-" + row.modelData.id
                    Accessible.name: row.modelData.name
                    checked: page.plugins.activeIds.includes(row.modelData.id)
                    onToggled: page.plugins.setEnabled(row.modelData.id, checked)
                }
            }
        }

        Kirigami.Heading {
            visible: page.pluginPackages !== null
            level: 2
            text: qsTr("Stored packages")
        }

        QQC.Label {
            visible: page.pluginPackages !== null
            Layout.fillWidth: true
            text: qsTr("Import OsmAnd .osf packages and enable their map styles and online maps. Other resources stay in the original package.")
            wrapMode: Text.Wrap
        }

        QQC.Button {
            visible: page.pluginPackages !== null
            objectName: "importPluginPackage"
            text: qsTr("Import package…")
            icon.name: "document-open"
            onClicked: importPicker.open()
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            text: page.pluginPackages?.error ?? ""
            visible: text.length > 0
        }

        Kirigami.InlineMessage {
            objectName: "pluginFeedError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Warning
            text: page.pluginPackages?.feedError ?? ""
            visible: text.length > 0
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        QQC.Button {
            objectName: "retryPluginFeeds"
            visible: (page.pluginPackages?.feedError ?? "").length > 0
            text: qsTr("Retry")
            onClicked: page.pluginPackages.retryDownloadFeeds()
        }

        Repeater {
            model: page.pluginPackages?.packages ?? []
            delegate: ColumnLayout {
                id: packageRow
                objectName: "storedPluginPackage"
                required property var modelData
                Layout.fillWidth: true

                QQC.Label {
                    objectName: "storedPluginName"
                    Layout.fillWidth: true
                    text: packageRow.modelData.name
                    textFormat: Text.PlainText
                    font.bold: true
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    Layout.fillWidth: true
                    text: packageRow.modelData.description
                    textFormat: Text.PlainText
                    visible: text.length > 0
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: packageRow.modelData.stylePlugins
                    delegate: RowLayout {
                        id: stylePlugin
                        required property var modelData
                        Layout.fillWidth: true

                        QQC.Label {
                            Layout.fillWidth: true
                            text: stylePlugin.modelData.name
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            visible: packageRow.modelData.stylePlugins.length > 1
                        }
                        QQC.Button {
                            objectName: "stylePlugin-" + stylePlugin.modelData.id
                            text: stylePlugin.modelData.hasRouting || stylePlugin.modelData.hasPoiFilters || stylePlugin.modelData.hasQuickActions || stylePlugin.modelData.hasDownloads
                                ? (stylePlugin.modelData.enabled ? qsTr("Disable plugin resources") : qsTr("Enable plugin resources"))
                                : stylePlugin.modelData.hasProfiles
                                ? (stylePlugin.modelData.hasStyles || stylePlugin.modelData.hasRasterSources
                                   ? (stylePlugin.modelData.enabled ? qsTr("Disable plugin resources") : qsTr("Enable plugin resources"))
                                   : (stylePlugin.modelData.enabled ? qsTr("Disable app profiles") : qsTr("Enable app profiles")))
                                : stylePlugin.modelData.hasRasterSources
                                ? (stylePlugin.modelData.enabled ? qsTr("Disable map resources") : qsTr("Enable map resources"))
                                : (stylePlugin.modelData.enabled ? qsTr("Disable map styles") : qsTr("Enable map styles"))
                            onClicked: page.pluginPackages.setStylePluginEnabled(
                                           stylePlugin.modelData.id, !stylePlugin.modelData.enabled)
                        }
                    }
                }
                RowLayout {
                    QQC.Button {
                        objectName: "updatePluginPackage"
                        text: qsTr("Update…")
                        Accessible.name: packageRow.modelData.name.trim().length > 0
                            ? qsTr("Update %1").arg(packageRow.modelData.name)
                            : qsTr("Update package")
                        enabled: !packageRow.modelData.stylePlugins.some(plugin => plugin.enabled)
                        onClicked: {
                            updatePicker.key = packageRow.modelData.key
                            updatePicker.open()
                        }
                    }
                    QQC.Button {
                        objectName: "exportPluginPackage"
                        text: qsTr("Export…")
                        Accessible.name: packageRow.modelData.name.trim().length > 0
                            ? qsTr("Export %1").arg(packageRow.modelData.name)
                            : qsTr("Export package")
                        icon.name: "document-save"
                        onClicked: {
                            exportPicker.key = packageRow.modelData.key
                            exportPicker.open()
                        }
                    }
                    QQC.Button {
                        objectName: "removePluginPackage"
                        text: qsTr("Remove…")
                        Accessible.name: packageRow.modelData.name.trim().length > 0
                            ? qsTr("Remove %1").arg(packageRow.modelData.name)
                            : qsTr("Remove package")
                        icon.name: "edit-delete"
                        enabled: !packageRow.modelData.stylePlugins.some(plugin => plugin.enabled)
                        onClicked: {
                            removeDialog.key = packageRow.modelData.key
                            removeDialog.packageName = packageRow.modelData.name
                            removeDialog.open()
                        }
                    }
                }
            }
        }
    }
}

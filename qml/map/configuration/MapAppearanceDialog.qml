pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: appearance
    required property MapView mapView
    property ApplicationProfiles profiles
    required property bool skiEnabled
    required property real dialogWidth
    property int selectionGeneration: 0
    property var activeStylePicker: null

    Component.onDestruction: mapView.endMapAppearancePreview()
    Connections {
        target: appearance.profiles
        function onActiveChanged() {
            appearance.cancelStyleRequests()
            if (appearance.opened)
                appearance.reject()
        }
    }
    objectName: "mapAppearanceDialog"
    title: qsTranslate("ConfigureMapPage", "Map appearance")
    modal: true
    anchors.centerIn: QQC.Overlay.overlay
    width: appearance.dialogWidth
    height: Math.min(implicitHeight, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
    property string styleError: ""
    function preview() {
        if (styleChoice.currentIndex >= 0 && magnifier.currentIndex >= 0 && textScale.currentIndex >= 0
                && !appearance.mapView.previewMapAppearance(styleChoice.currentValue, magnifier.currentValue, textScale.currentValue))
            styleError = qsTranslate("ConfigureMapPage", "Unable to preview this map appearance.")
    }
    onAboutToShow: {
        selectionGeneration++
        styleChoice.currentIndex = styleChoice.indexOfValue(appearance.mapView.mapStyle)
        magnifier.selectValue(appearance.mapView.mapMagnifier)
        textScale.selectValue(appearance.mapView.mapTextScale)
        styleError = ""
        preview()
    }
    function cancelStyleRequests() {
        selectionGeneration++
        const picker = activeStylePicker
        if (picker) {
            activeStylePicker = null
            picker.close()
            picker.destroy()
        }
        removeStyle.reject()
    }
    onAboutToHide: cancelStyleRequests()
    onClosed: appearance.mapView.endMapAppearancePreview()
    footer: QQC.DialogButtonBox {
        standardButtons: QQC.DialogButtonBox.Cancel
        onRejected: appearance.reject()
        QQC.Button {
            objectName: "applyMapAppearance"
            text: qsTranslate("ConfigureMapPage", "Apply")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ApplyRole
            onClicked: {
                if (appearance.mapView.setMapAppearance(styleChoice.currentValue, magnifier.currentValue,
                                                    textScale.currentValue))
                    appearance.accept()
                else
                    appearance.styleError = qsTranslate("ConfigureMapPage", "Unable to apply this map appearance.")
            }
        }
    }

    contentItem: QQC.ScrollView {
      id: appearanceScroll
      objectName: "mapAppearanceScroll"
      contentWidth: availableWidth
      implicitHeight: appearanceContent.implicitHeight
      clip: true
      ColumnLayout {
        id: appearanceContent
        width: appearanceScroll.availableWidth
        Item {
            id: appearancePreview
            objectName: "mapAppearancePreview"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 5
            Binding {
                target: appearance.mapView
                property: "parent"
                value: appearancePreview
                when: appearance.visible
            }
        }
        QQC.Label { text: qsTranslate("ConfigureMapPage", "Map style") }
        QQC.ComboBox {
            id: styleChoice
            objectName: "mapStyleChoice"
            delegate: QQC.ItemDelegate {
                required property int index
                required property var modelData
                objectName: "mapStyle-" + modelData.id
                width: styleChoice.width
                text: modelData[styleChoice.textRole]
                highlighted: styleChoice.highlightedIndex === index
            }
            Layout.fillWidth: true
            Accessible.name: qsTranslate("ConfigureMapPage", "Map style")
            model: appearance.mapView.mapStyles.filter(style =>
                style.id !== "skimap" || appearance.skiEnabled || style.id === appearance.mapView.mapStyle)
            textRole: "name"
            valueRole: "id"
            onActivated: appearance.preview()
        }
        RowLayout {
            Layout.fillWidth: true
            QQC.Button {
                objectName: "importMapStyle"
                text: qsTranslate("ConfigureMapPage", "Import style…")
                icon.name: "document-open"
                onClicked: {
                    if (!appearance.opened || appearance.activeStylePicker)
                        return
                    const picker = stylePickerComponent.createObject(appearance, { generation: appearance.selectionGeneration })
                    appearance.activeStylePicker = picker
                    picker.open()
                }
            }
            QQC.Button {
                objectName: "removeMapStyle"
                text: qsTranslate("ConfigureMapPage", "Remove")
                icon.name: "edit-delete"
                visible: styleChoice.currentIndex >= 0 && appearance.mapView.isExternalMapStyle(styleChoice.currentValue)
                enabled: styleChoice.currentValue !== appearance.mapView.mapStyle
                onClicked: {
                    removeStyle.styleId = styleChoice.currentValue
                    removeStyle.styleName = styleChoice.currentText
                    removeStyle.generation = appearance.selectionGeneration
                    removeStyle.open()
                }
            }
        }
        QQC.Label {
            objectName: "mapStyleError"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: text.length > 0
            text: appearance.styleError
            color: Kirigami.Theme.negativeTextColor
        }
        QQC.Label { text: qsTranslate("ConfigureMapPage", "Map magnifier") }
        ScaleChoice {
            id: magnifier
            objectName: "mapMagnifier"
            Accessible.name: qsTranslate("ConfigureMapPage", "Map magnifier")
            choices: [25, 33, 50, 75, 100, 125, 150, 200, 300, 400]
            onActivated: appearance.preview()
        }
        QQC.Label { text: qsTranslate("ConfigureMapPage", "Text size") }
        ScaleChoice {
            id: textScale
            objectName: "mapTextScale"
            Accessible.name: qsTranslate("ConfigureMapPage", "Text size")
            choices: [33, 50, 75, 100, 125, 150, 200, 300]
            onActivated: appearance.preview()
        }
      }
    }

    Component { id: stylePickerComponent
      FileDialog {
        id: stylePicker
        property int generation
        objectName: "mapStylePicker"
        title: qsTranslate("ConfigureMapPage", "Choose an OsmAnd rendering style")
        nameFilters: [qsTranslate("ConfigureMapPage", "OsmAnd rendering styles (*.render.xml)")]
        onAccepted: {
            if (appearance.activeStylePicker !== stylePicker)
                return
            appearance.activeStylePicker = null
            if (generation === appearance.selectionGeneration && appearance.opened) {
                const id = appearance.mapView.importMapStyle(selectedFile)
                appearance.styleError = appearance.mapView.mapStyleError
                if (id.length > 0) {
                    styleChoice.currentIndex = styleChoice.indexOfValue(id)
                    appearance.preview()
                }
            }
            stylePicker.destroy()
        }
        onRejected: {
            if (appearance.activeStylePicker !== stylePicker)
                return
            appearance.activeStylePicker = null
            stylePicker.destroy()
        }
      }
    }

    QQC.Dialog {
        id: removeStyle
        parent: appearance.parent
        objectName: "removeMapStyleDialog"
        title: qsTranslate("ConfigureMapPage", "Remove map style?")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: appearance.dialogWidth
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        property string styleId: ""
        property string styleName: ""
        property int generation: -1
        onOpened: standardButton(QQC.Dialog.Yes).objectName = "confirmRemoveMapStyle"
        contentItem: QQC.Label {
            text: qsTranslate("ConfigureMapPage", "Remove the imported copy of %1?").arg(removeStyle.styleName)
            wrapMode: Text.Wrap
        }
        onAccepted: {
            if (generation !== appearance.selectionGeneration || !appearance.opened)
                return
            const removed = appearance.mapView.removeMapStyle(styleId)
            appearance.styleError = appearance.mapView.mapStyleError
            if (removed) {
                styleChoice.currentIndex = styleChoice.indexOfValue(appearance.mapView.mapStyle)
                appearance.preview()
            }
        }
    }

    component ScaleChoice: QQC.ComboBox {
        id: scale
        required property var choices
        Layout.fillWidth: true
        function selectValue(value) {
            model = choices.includes(value)
                ? choices : choices.concat([value]).sort((a, b) => a - b)
            currentIndex = indexOfValue(value)
        }
        displayText: currentIndex < 0 ? "" : qsTranslate("ConfigureMapPage", "%1%").arg(currentValue)
        delegate: QQC.ItemDelegate {
            required property int index
            required property int modelData
            objectName: scale.objectName + "-" + modelData
            width: scale.width
            text: qsTranslate("ConfigureMapPage", "%1%").arg(modelData)
            highlighted: scale.highlightedIndex === index
        }
    }

}

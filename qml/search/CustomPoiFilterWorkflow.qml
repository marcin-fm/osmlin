import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Item {
    id: workflow

    width: 0
    height: 0
    visible: false
    required property var search
    required property real availableWidth
    required property real availableHeight
    signal categoryChosen(string filterId)

    function edit(id: string) { filterEditor.edit(id) }
    function remove(id: string) {
        removeFilter.filterId = id
        removeFilter.open()
    }

    property QQC.Dialog filterEditor: QQC.Dialog {
        id: filterEditor
        objectName: "customPoiFilterEditor"
        title: filterId.length ? qsTranslate("SearchPage", "Edit POI filter") : qsTranslate("SearchPage", "New POI filter")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(workflow.availableWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        property string filterId: ""
        property var selection: ({})
        property var conditions: ({})
        property var catalog: []
        property string error: ""
        readonly property var shownCategories: catalog.filter(entry =>
            entry.title.toLocaleLowerCase().includes(categoryQuery.text.trim().toLocaleLowerCase()))

        function includesCategory(key: string): bool {
            return Object.prototype.hasOwnProperty.call(selection, key)
        }

        function edit(id: string) {
            filterId = id
            const filter = search.customFilter(id)
            selection = filter.categories ?? ({})
            conditions = filter.conditions ?? ({})
            catalog = search.filterableCategories()
            categoryQuery.text = ""
            filterTitle.text = filter.title ?? ""
            filterName.text = filter.name ?? ""
            error = ""
            open()
        }

        function selectTypes(key: string, value: var) {
            const next = Object.assign({}, selection)
            if (value !== null && !value.length)
                delete next[key]
            else
                next[key] = value
            selection = next
        }

        contentItem: ColumnLayout {
            QQC.TextField {
                id: filterTitle
                objectName: "customPoiFilterTitle"
                Layout.fillWidth: true
                placeholderText: qsTranslate("SearchPage", "Filter name")
                Accessible.name: placeholderText
            }
            QQC.TextField {
                id: filterName
                objectName: "customPoiNameConstraint"
                Layout.fillWidth: true
                placeholderText: qsTranslate("SearchPage", "Filter by place name (optional)")
                Accessible.name: placeholderText
            }
            QQC.Label { text: qsTranslate("SearchPage", "Categories and types") }
            QQC.TextField {
                id: categoryQuery
                objectName: "customPoiCategoryQuery"
                Layout.fillWidth: true
                placeholderText: qsTranslate("SearchPage", "Find a category")
                Accessible.name: placeholderText
            }
            ListView {
                id: filterCategories
                objectName: "customPoiFilterCategories"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(Kirigami.Units.gridUnit * 3, Math.min(contentHeight, workflow.availableHeight * 0.29))
                clip: true
                model: filterEditor.shownCategories
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    readonly property var selected: filterEditor.selection[modelData.key]
                    width: filterCategories.width
                    objectName: "customPoiCategory-" + modelData.key
                    text: !filterEditor.includesCategory(modelData.key) ? modelData.title
                        : selected == null ? qsTranslate("SearchPage", "%1 · All types").arg(modelData.title)
                        : qsTranslate("SearchPage", "%1 · %2 types").arg(modelData.title).arg(selected.length)
                    onClicked: typePicker.edit(modelData)
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, implicitWidth)
                    visible: !filterCategories.count
                    text: qsTranslate("SearchPage", "No matching categories")
                }
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
            }
            QQC.Button {
                objectName: "customPoiConditions"
                Layout.fillWidth: true
                enabled: Object.keys(filterEditor.selection).length > 0
                text: qsTranslate("SearchPage", "Opening hours and attributes")
                onClicked: conditionPicker.edit()
            }
            Kirigami.InlineMessage {
                objectName: "customPoiFilterError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: filterEditor.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "saveCustomPoiFilter"
                Layout.alignment: Qt.AlignRight
                text: qsTranslate("SearchPage", "Save")
                onClicked: {
                    const id = search.saveCustomFilter(filterEditor.filterId, filterTitle.text,
                        filterName.text, filterEditor.selection, filterEditor.conditions)
                    if (!id.length) {
                        filterEditor.error = search.filterError
                        return
                    }
                    filterEditor.close()
                    categoryChosen(id)
                }
            }
        }
    }

    property QQC.Dialog conditionPicker: QQC.Dialog {
        id: conditionPicker
        objectName: "customPoiConditionDialog"
        title: qsTranslate("SearchPage", "Opening hours and attributes")
        anchors.centerIn: QQC.Overlay.overlay
        width: filterEditor.width
        height: Math.min(implicitHeight, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        property var groups: []
        property var selected: ({})
        onOpened: {
            standardButton(QQC.Dialog.Ok).objectName = "confirmCustomPoiConditions"
            standardButton(QQC.Dialog.Cancel).objectName = "cancelCustomPoiConditions"
        }
        onAccepted: filterEditor.conditions = ({
            openNow: openNow.checked,
            openAlways: openAlways.checked,
            attributes: selected
        })

        function edit() {
            groups = search.filterableConditions(filterEditor.selection)
            const previous = filterEditor.conditions
            selected = previous.attributes ?? ({})
            openNow.checked = previous.openNow ?? false
            openAlways.checked = previous.openAlways ?? false
            open()
        }

        function choose(group: string, key: string, enabled: bool) {
            let values = Array.from(selected[group] ?? [])
            if (enabled)
                values.push(key)
            else
                values = values.filter(value => value !== key)
            const next = Object.assign({}, selected)
            next[group] = values
            selected = next
        }

        contentItem: QQC.ScrollView {
            id: conditionScroll
            objectName: "customPoiConditionScroll"
            clip: true
            contentWidth: availableWidth
            implicitHeight: conditionColumn.implicitHeight
            ColumnLayout {
                id: conditionColumn
                width: conditionScroll.availableWidth
                QQC.CheckBox {
                    id: openNow
                    objectName: "customPoiOpenNow"
                    text: qsTranslate("SearchPage", "Open now")
                }
                QQC.CheckBox {
                    id: openAlways
                    objectName: "customPoiOpenAlways"
                    text: qsTranslate("SearchPage", "Open 24/7")
                }
                QQC.ComboBox {
                    id: conditionGroup
                    objectName: "customPoiConditionGroup"
                    Layout.fillWidth: true
                    visible: count > 0
                    model: conditionPicker.groups
                    textRole: "title"
                    valueRole: "key"
                    Accessible.name: qsTranslate("SearchPage", "Attribute group")
                }
                ColumnLayout {
                    id: conditionList
                    Layout.fillWidth: true
                    spacing: 0
                    readonly property var group: conditionPicker.groups[conditionGroup.currentIndex]
                    Repeater {
                        model: conditionList.group?.values ?? []
                        QQC.CheckDelegate {
                            required property var modelData
                            objectName: "customPoiCondition-" + modelData.key
                            Layout.fillWidth: true
                            text: modelData.title
                            checked: (conditionPicker.selected[conditionList.group.key] ?? []).includes(modelData.key)
                            onToggled: conditionPicker.choose(conditionList.group.key, modelData.key, checked)
                        }
                    }
                }
                QQC.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: qsTranslate("SearchPage", "Any selected value may match within a group. All selected groups must match.")
                }
            }
        }
    }

    property QQC.Dialog typePicker: QQC.Dialog {
        id: typePicker
        objectName: "customPoiTypesDialog"
        readonly property var shownTypes: types.filter(entry =>
            entry.title.toLocaleLowerCase().includes(typeQuery.text.trim().toLocaleLowerCase()))
        anchors.centerIn: QQC.Overlay.overlay
        width: filterEditor.width
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        property string category: ""
        property var types: []
        property var selected: []
        onOpened: standardButton(QQC.Dialog.Ok).objectName = "confirmCustomPoiTypes"

        function edit(entry: var) {
            category = entry.key
            title = entry.title
            types = entry.types
            typeQuery.text = ""
            const saved = filterEditor.selection[category]
            selected = !filterEditor.includesCategory(category) ? []
                : saved == null ? types.map(type => type.key) : Array.from(saved)
            open()
        }

        onAccepted: filterEditor.selectTypes(category, selected.length === types.length ? null : selected)

        contentItem: ColumnLayout {
            QQC.CheckBox {
                objectName: "customPoiAllTypes"
                Layout.fillWidth: true
                text: qsTranslate("SearchPage", "All types")
                tristate: true
                checkState: !typePicker.selected.length ? Qt.Unchecked
                    : typePicker.selected.length === typePicker.types.length ? Qt.Checked : Qt.PartiallyChecked
                nextCheckState: function() {
                    if (checkState === Qt.Checked) {
                        typePicker.selected = []
                        return Qt.Unchecked
                    }
                    typePicker.selected = typePicker.types.map(type => type.key)
                    return Qt.Checked
                }
            }
            QQC.TextField {
                id: typeQuery
                objectName: "customPoiTypeQuery"
                Layout.fillWidth: true
                placeholderText: qsTranslate("SearchPage", "Find a type")
                Accessible.name: placeholderText
            }
            ListView {
                id: typeList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(Kirigami.Units.gridUnit * 3, Math.min(contentHeight, workflow.availableHeight * 0.39))
                clip: true
                model: typePicker.shownTypes
                delegate: QQC.CheckDelegate {
                    required property var modelData
                    objectName: "customPoiType-" + modelData.key
                    width: typeList.width
                    text: modelData.title
                    checked: typePicker.selected.includes(modelData.key)
                    onToggled: {
                        if (checked && !typePicker.selected.includes(modelData.key))
                            typePicker.selected = [...typePicker.selected, modelData.key]
                        else if (!checked)
                            typePicker.selected = typePicker.selected.filter(key => key !== modelData.key)
                    }
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, implicitWidth)
                    visible: !typeList.count
                    text: qsTranslate("SearchPage", "No matching types")
                }
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
            }
        }
    }

    property QQC.Dialog removeFilter: QQC.Dialog {
        id: removeFilter
        objectName: "removeCustomPoiFilterDialog"
        title: qsTranslate("SearchPage", "Remove POI filter?")
        anchors.centerIn: QQC.Overlay.overlay
        width: filterEditor.width
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        property string filterId: ""
        onOpened: standardButton(QQC.Dialog.Yes).objectName = "confirmRemoveCustomPoiFilter"
        onAccepted: search.removeCustomFilter(filterId)
    }


}

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: editor
    objectName: "osmPoiEditor"
    required property OsmPoiEdits edits
    property var source: ({})
    property var originalTypeTags: ({})
    property string error
    signal saved

    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
    modal: true
    title: source.id ? qsTr("Edit point of interest") : qsTr("Add point of interest")

    function showFor(point) {
        source = point
        error = ""
        originalTypeTags = point.type ? edits.typeTags(point.type) : ({})
        const tags = point.tags ?? ({})
        nameField.text = tags.name ?? ""
        hoursField.text = tags.opening_hours ?? ""
        typeFilter.clear()
        typeBox.currentIndex = 0
        const lines = []
        for (const key of Object.keys(tags).sort()) {
            if (key !== "name" && key !== "opening_hours")
                lines.push(key + "=" + tags[key].replace(/\\/g, "\\\\").replace(/\r/g, "\\r").replace(/\n/g, "\\n"))
        }
        extraTags.text = lines.join("\n")
        open()
    }

    function saveDraft() {
        const tags = Object.create(null)
        const selected = typeBox.currentValue
        for (const line of extraTags.text.split("\n")) {
            if (!line.trim().length)
                continue
            const separator = line.indexOf("=")
            const key = separator < 0 ? "" : line.slice(0, separator).trim()
            const value = line.slice(separator + 1).replace(/\\([\\rn])/g, (_, code) => {
                if (code === "r")
                    return "\r"
                if (code === "n")
                    return "\n"
                return "\\"
            })
            if (!key.length || !value.length || key in tags || key === "name" || key === "opening_hours") {
                error = qsTr("Enter one unique key=value tag on each line. Use the fields above for the name and opening hours.")
                return
            }
            if (!selected || originalTypeTags[key] !== value)
                tags[key] = value
        }
        if (selected) {
            const typeTags = edits.typeTags(selected)
            for (const key of Object.keys(typeTags))
                tags[key] = typeTags[key]
        }
        if (nameField.text.trim().length)
            tags.name = nameField.text.trim()
        if (hoursField.text.trim().length)
            tags.opening_hours = hoursField.text.trim()
        if (edits.save(source, tags)) {
            close()
            saved()
        } else {
            error = edits.error
        }
    }

    contentItem: QQC.ScrollView {
        clip: true
        contentWidth: availableWidth
        implicitHeight: Math.min(fields.implicitHeight, editor.parent.height * 0.62)
        ColumnLayout {
            id: fields
            width: parent.width
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Save a local OpenStreetMap draft. It will not be uploaded.")
            }
            QQC.TextField {
                id: nameField
                objectName: "osmPoiName"
                Layout.fillWidth: true
                placeholderText: qsTr("Name")
                Accessible.name: placeholderText
                maximumLength: 255
            }
            QQC.TextField {
                id: typeFilter
                objectName: "osmPoiTypeFilter"
                Layout.fillWidth: true
                placeholderText: qsTr("Find a POI type")
                Accessible.name: placeholderText
            }
            QQC.ComboBox {
                id: typeBox
                objectName: "osmPoiType"
                Layout.fillWidth: true
                textRole: "title"
                valueRole: "id"
                model: {
                    const filter = typeFilter.text.trim().toLowerCase()
                    const items = filter.length ? editor.edits.types.filter(row => row.title.toLowerCase().includes(filter)) : []
                    return [{id: "", title: editor.source.id ? qsTr("Keep current type") : qsTr("Choose a type or enter tags")}].concat(items)
                }
            }
            QQC.TextField {
                id: hoursField
                objectName: "osmPoiHours"
                Layout.fillWidth: true
                placeholderText: qsTr("Opening hours")
                Accessible.name: placeholderText
                maximumLength: 255
            }
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("OpenStreetMap tags (key=value per line)")
                wrapMode: Text.Wrap
            }
            QQC.TextArea {
                id: extraTags
                objectName: "osmPoiTags"
                Layout.fillWidth: true
                Accessible.name: qsTr("OpenStreetMap tags")
                placeholderText: "amenity=cafe"
                wrapMode: Text.Wrap
            }
        }
    }
    footer: ColumnLayout {
        spacing: 0
        Kirigami.InlineMessage {
            objectName: "osmPoiEditorError"
            Layout.fillWidth: true
            visible: editor.error.length > 0
            type: Kirigami.MessageType.Error
            text: editor.error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        QQC.DialogButtonBox {
            Layout.fillWidth: true
            QQC.Button {
                objectName: "saveOsmPoiDraft"
                text: qsTr("Save draft")
                onClicked: editor.saveDraft()
            }
            QQC.Button {
                text: qsTr("Cancel")
                onClicked: editor.close()
            }
        }
    }
}

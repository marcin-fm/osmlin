pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.Dialog {
    id: outline

    required property var sections
    required property Repeater sectionRepeater
    required property Flickable scrollView
    required property string headingObjectNamePrefix
    readonly property int firstHeading: sections.length && !sections[0].heading ? 1 : 0
    signal sectionChosen

    function showSection(index) {
        const section = sectionRepeater.itemAt(index)
        if (!section)
            return
        const y = section.mapToItem(scrollView.contentItem, 0, 0).y
        scrollView.contentY = Math.max(scrollView.originY, Math.min(y,
            scrollView.originY + scrollView.contentHeight - scrollView.height))
    }

    standardButtons: Kirigami.Dialog.Close
    ColumnLayout {
        Repeater {
            model: outline.sections.slice(outline.firstHeading)
            delegate: QQC.ItemDelegate {
                required property var modelData
                required property int index
                objectName: outline.headingObjectNamePrefix + index
                Layout.fillWidth: true
                Layout.leftMargin: Math.max(0, modelData.level - 2) * Kirigami.Units.smallSpacing
                text: modelData.heading
                onClicked: {
                    outline.sectionChosen()
                    outline.showSection(index + outline.firstHeading)
                    outline.close()
                }
            }
        }
    }
}

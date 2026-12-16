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
                    const scroll = outline.scrollView
                    const section = outline.sectionRepeater.itemAt(index + outline.firstHeading)
                    const y = section.mapToItem(scroll.contentItem, 0, 0).y
                    scroll.contentY = Math.max(scroll.originY, Math.min(y,
                        scroll.originY + scroll.contentHeight - scroll.height))
                    outline.close()
                }
            }
        }
    }
}

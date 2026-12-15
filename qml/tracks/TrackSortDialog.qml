pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Popup {
    id: sortDialog
    required property TrackList sortList
    required property Tracks tracks
    required property string folder
    objectName: "trackSortDialog"
    property bool subfolders: false
    readonly property bool compact: parent.width < Kirigami.Units.gridUnit * 36
    readonly property color foreground: Kirigami.Theme.textColor
    readonly property color accent: Kirigami.Theme.backgroundColor.hslLightness < 0.5
        ? "#ffae25" : "#915000"
    readonly property var sortIcons: ({
        [Tracks.Nearest]: "find-location",
        [Tracks.NearestToMapCenter]: "map-flat",
        [Tracks.LastModified]: "clock",
        [Tracks.NameAscending]: "view-sort-ascending-name",
        [Tracks.NameDescending]: "view-sort-descending-name",
        [Tracks.DateAscending]: "view-calendar",
        [Tracks.DateDescending]: "view-calendar",
        [Tracks.DistanceDescending]: "view-sort-descending",
        [Tracks.DistanceAscending]: "view-sort-ascending",
        [Tracks.DurationDescending]: "chronometer",
        [Tracks.DurationAscending]: "chronometer",
        [Tracks.ValueDescending]: "view-sort-descending",
        [Tracks.ValueAscending]: "view-sort-ascending"
    })
    parent: QQC.Overlay.overlay
    width: compact ? parent.width : Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
    height: Math.min(implicitHeight, parent.height)
    x: (parent.width - width) / 2
    y: compact ? parent.height - height : (parent.height - height) / 2
    modal: true
    focus: true
    padding: compact ? 0 : Kirigami.Units.largeSpacing
    closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
    onAboutToShow: sortOptions.contentItem.contentY = 0

    function start(sortSubfolders: bool) {
        subfolders = sortSubfolders
        open()
    }

    contentItem: ColumnLayout {
        spacing: 0
        QQC.Label {
            text: sortDialog.subfolders ? qsTranslate("TracksPage", "Sort subfolders") : qsTranslate("TracksPage", "Sort by")
            Accessible.role: Accessible.Heading
            Layout.fillWidth: true
            Layout.margins: sortDialog.compact ? 16 : Kirigami.Units.largeSpacing
            font: sortDialog.compact ? Qt.font({pixelSize: 16}) : Kirigami.Theme.defaultFont
            color: Qt.alpha(sortDialog.foreground, 0.78)
            wrapMode: Text.Wrap
        }
        QQC.ScrollView {
            id: sortOptions
            objectName: "trackSortOptions"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: options.implicitHeight
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: options
                width: parent.width
                spacing: 0
                Repeater {
                    model: sortDialog.sortList.sortOptions
                    QQC.RadioDelegate {
                        id: option
                        required property var modelData
                        objectName: "trackSortOption" + modelData.mode
                        focusPolicy: Qt.StrongFocus
                        Layout.fillWidth: true
                        text: modelData.label
                        checked: !sortDialog.subfolders && sortDialog.sortList.sortMode === modelData.mode
                        icon.name: sortDialog.compact ? sortDialog.sortIcons[modelData.mode] : ""
                        icon.width: 24
                        icon.height: 24
                        icon.color: checked ? sortDialog.accent : Qt.alpha(sortDialog.foreground, 0.68)
                        font: sortDialog.compact ? Qt.font({pixelSize: 16}) : Kirigami.Theme.defaultFont
                        leftPadding: sortDialog.compact ? 16 : Kirigami.Units.largeSpacing
                        rightPadding: sortDialog.compact ? 16 : Kirigami.Units.largeSpacing * 2
                        spacing: sortDialog.compact ? 32 : Kirigami.Units.smallSpacing
                        implicitHeight: Math.max(sortDialog.compact ? 48 : 0,
                                                 implicitContentHeight + topPadding + bottomPadding)
                        contentItem: RowLayout {
                            spacing: option.spacing

                            Kirigami.Icon {
                                objectName: "trackSortIcon" + option.modelData.mode
                                source: option.icon.name
                                color: option.icon.color
                                isMask: true
                                visible: sortDialog.compact
                                Layout.preferredWidth: option.icon.width
                                Layout.preferredHeight: option.icon.height
                            }
                            QQC.Label {
                                text: option.text
                                font: option.font
                                color: sortDialog.foreground
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }
                        indicator: QQC.Label {
                            objectName: "trackSortCheck" + modelData.mode
                            x: parent.width - width - Kirigami.Units.largeSpacing
                            anchors.verticalCenter: parent.verticalCenter
                            text: "✓"
                            color: Kirigami.Theme.highlightColor
                            visible: !sortDialog.compact && parent.checked
                        }
                        Rectangle {
                            objectName: "trackSortDivider" + modelData.mode
                            x: sortDialog.compact && !option.mirrored ? 72 : 0
                            y: parent.height - height
                            width: parent.width - (sortDialog.compact ? 72 : 0)
                            height: 1
                            color: Kirigami.Theme.textColor
                            opacity: 0.15
                            visible: modelData.mode === Tracks.LastModified
                                || modelData.mode === Tracks.NameDescending
                                || modelData.mode === Tracks.DateDescending
                                || modelData.mode === Tracks.DistanceAscending
                        }
                        onClicked: {
                            const saved = sortDialog.subfolders
                                ? sortDialog.tracks.setSubfolderSortMode(sortDialog.folder, modelData.mode)
                                : sortDialog.sortList.setSortMode(modelData.mode)
                            if (saved)
                                sortDialog.close()
                            checked = Qt.binding(() => !sortDialog.subfolders && sortDialog.sortList.sortMode === modelData.mode)
                        }
                    }
                }
            }
        }
        QQC.Button {
            id: cancelSort
            objectName: "cancelTrackSort"
            text: qsTranslate("TracksPage", "Cancel")
            Layout.fillWidth: true
            Layout.margins: sortDialog.compact ? 16 : 0
            Layout.minimumHeight: sortDialog.compact ? 36 : 0
            onClicked: sortDialog.close()
            contentItem: QQC.Label {
                text: cancelSort.text
                font: cancelSort.font
                color: sortDialog.compact ? sortDialog.accent : cancelSort.palette.buttonText
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: panoramax ? "panoramaxSettingsDialog" : "mapillarySettingsDialog"
    property StreetImageryLayer layer
    property bool panoramax: false
    property bool compactLayout: false
    title: panoramax ? qsTr("Panoramax street imagery") : qsTr("Street-level imagery")
    parent: QQC.Overlay.overlay
    x: Math.round(((parent?.width ?? width) - width) / 2)
    y: Math.round(((parent?.height ?? height) - height) / (compactLayout ? 1 : 2))
    margins: compactLayout ? 0 : Kirigami.Units.largeSpacing
    modal: true
    focus: true
    readonly property real maximumWidth: Kirigami.Units.gridUnit * 24
    property string selectedContributorId: ""
    property string selectedContributorLabel: ""
    property bool contributorUnresolved: false
    width: compactLayout ? (parent?.width ?? maximumWidth)
        : Math.min((parent?.width ?? maximumWidth) - 2 * Kirigami.Units.largeSpacing, maximumWidth)
    height: Math.min(implicitHeight, (parent?.height ?? implicitHeight) - 2 * Kirigami.Units.largeSpacing)
    padding: 0

    component SectionRule: Kirigami.Separator {
        Layout.fillWidth: true
    }

    component FilterSwitch: ContrastSwitchDelegate {
        Layout.fillWidth: true
        implicitHeight: Math.max(Kirigami.Units.gridUnit * 2.8,
                                 implicitContentHeight + topPadding + bottomPadding)
    }

    function toDate(text) {
        const parts = /^(\d{4})-(\d{2})-(\d{2})$/.exec(text)
        if (!parts)
            return undefined
        const date = new Date(2000, 0, 1)
        date.setFullYear(Number(parts[1]), Number(parts[2]) - 1, Number(parts[3]))
        return Qt.formatDate(date, "yyyy-MM-dd") === text ? date : undefined
    }

    onOpened: {
        settingsFlick.contentY = 0
        fromDate.text = layer ? Qt.formatDate(layer.from, "yyyy-MM-dd") : ""
        throughDate.text = layer ? Qt.formatDate(layer.through, "yyyy-MM-dd") : ""
        panorama.checked = layer?.panoramaOnly ?? false
        selectedContributorId = layer?.contributor ?? ""
        selectedContributorLabel = layer?.contributorLabel ?? ""
        contributor.text = selectedContributorLabel || selectedContributorId
        contributorUnresolved = false
        filterError.visible = false
    }
    onClosed: {
        lookupDelay.stop()
        if (panoramax && layer) layer.cancelContributorLookup()
    }

    Timer {
        id: lookupDelay
        interval: 400
        onTriggered: {
            if (dialog.opened && dialog.panoramax && contributor.text.trim())
                dialog.layer.lookupContributor(contributor.text)
        }
    }

    QQC.Dialog {
        id: datePicker
        objectName: "imageryDatePicker"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: targetFrom ? qsTr("From date") : qsTr("Through date")
        width: Math.min(20 * Kirigami.Units.gridUnit,
                        (parent?.width ?? 20 * Kirigami.Units.gridUnit) - 2 * Kirigami.Units.largeSpacing)
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "imageryDateCancel"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "imageryDateAccept"
                text: qsTr("OK")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
        property bool targetFrom: true
        property date chosen: new Date()
        property int shownYear: chosen.getFullYear()
        property int shownMonth: chosen.getMonth()
        function validChoice(date) {
            return date && !isNaN(date.getTime()) && date.getFullYear() >= 1 && date.getFullYear() <= 9999
        }
        function monthDate(year, month) {
            const date = new Date(2000, 0, 1)
            date.setFullYear(year, month, 1)
            return date
        }
        function pick(from) {
            targetFrom = from
            const existing = dialog.toDate(from ? fromDate.text : throughDate.text)
            chosen = existing ?? new Date()
            shownYear = chosen.getFullYear()
            shownMonth = chosen.getMonth()
            open()
        }
        onAccepted: {
            if (targetFrom) fromDate.text = Qt.formatDate(chosen, "yyyy-MM-dd")
            else throughDate.text = Qt.formatDate(chosen, "yyyy-MM-dd")
        }
        contentItem: ColumnLayout {
            RowLayout {
                QQC.Button {
                    objectName: "imageryPreviousMonth"
                    text: "‹"
                    Accessible.name: qsTr("Previous month")
                    enabled: datePicker.shownYear > 1 || datePicker.shownMonth > 0
                    onClicked: {
                        const d = datePicker.monthDate(datePicker.shownYear, datePicker.shownMonth - 1)
                        datePicker.shownYear = d.getFullYear()
                        datePicker.shownMonth = d.getMonth()
                    }
                }
                QQC.Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    objectName: "imageryMonthHeading"
                    text: Qt.formatDate(datePicker.monthDate(datePicker.shownYear, datePicker.shownMonth), "MMMM yyyy")
                }
                QQC.Button {
                    objectName: "imageryNextMonth"
                    text: "›"
                    Accessible.name: qsTr("Next month")
                    enabled: datePicker.shownYear < 9999 || datePicker.shownMonth < 11
                    onClicked: {
                        const d = datePicker.monthDate(datePicker.shownYear, datePicker.shownMonth + 1)
                        datePicker.shownYear = d.getFullYear()
                        datePicker.shownMonth = d.getMonth()
                    }
                }
            }
            QQC.DayOfWeekRow { locale: Qt.locale(); Layout.fillWidth: true }
            QQC.MonthGrid {
                objectName: "imageryMonthGrid"
                Layout.fillWidth: true
                month: datePicker.shownMonth
                year: datePicker.shownYear
                locale: Qt.locale()
                delegate: QQC.Label {
                    required property date date
                    required property int month
                    required property int index
                    enabled: datePicker.validChoice(date)
                    readonly property bool chosen: Qt.formatDate(date, "yyyy-MM-dd")
                        === Qt.formatDate(datePicker.chosen, "yyyy-MM-dd")
                    objectName: "imageryDay-" + Qt.formatDate(date, "yyyy-MM-dd")
                    property int calendarIndex: index
                    activeFocusOnTab: month === datePicker.shownMonth
                    Accessible.role: Accessible.Button
                    Accessible.name: Qt.locale().toString(date, Locale.LongFormat)
                    Accessible.selected: chosen
                    Accessible.onPressAction: datePicker.chosen = date
                    Keys.onSpacePressed: datePicker.chosen = date
                    Keys.onReturnPressed: datePicker.chosen = date
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    opacity: month === datePicker.shownMonth ? 1 : 0.4
                    text: date.getDate()
                    background: Rectangle {
                        color: parent.chosen ? Kirigami.Theme.highlightColor : "transparent"
                        border.color: Kirigami.Theme.highlightColor
                        border.width: parent.activeFocus ? 1 : 0
                        radius: 4
                    }
                }
                onClicked: function(date) {
                    if (datePicker.validChoice(date))
                        datePicker.chosen = date
                }
            }
            QQC.Label {
                objectName: "imagerySelectedDate"
                text: Qt.formatDate(datePicker.chosen, "yyyy-MM-dd")
                Layout.alignment: Qt.AlignHCenter
            }
        }
    }

    contentItem: Flickable {
      id: settingsFlick
      clip: true
      implicitHeight: settingsForm.implicitHeight + 2 * Kirigami.Units.largeSpacing
      contentHeight: implicitHeight
      flickableDirection: Flickable.VerticalFlick
      boundsBehavior: Flickable.StopAtBounds
      QQC.ScrollBar.vertical: QQC.ScrollBar {}

      ColumnLayout {
        id: settingsForm
        x: Kirigami.Units.largeSpacing
        y: Kirigami.Units.largeSpacing
        width: settingsFlick.width - 2 * Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            visible: !dialog.panoramax && !(dialog.layer?.available ?? false)
            wrapMode: Text.Wrap
            text: qsTr("A Mapillary access token is required. Set OSMLIN_MAPILLARY_ACCESS_TOKEN before starting osmlin.")
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: !!dialog.layer?.error
            text: dialog.layer?.error ?? ""
            wrapMode: Text.Wrap
        }
        QQC.Button {
            objectName: dialog.panoramax ? "retryPanoramax" : "retryMapillary"
            visible: !!dialog.layer?.error
            text: qsTr("Retry")
            onClicked: dialog.layer.retry()
        }
        FilterSwitch {
            objectName: dialog.panoramax ? "showPanoramaxInSettings" : "showMapillary"
            text: dialog.compactLayout ? dialog.title
                : dialog.panoramax ? qsTr("Show Panoramax on the map") : qsTr("Show Mapillary on the map")
            icon.name: checked ? "view-visible" : "view-hidden"
            enabled: dialog.layer?.available ?? false
            checked: dialog.layer?.showOnMap ?? false
            onToggled: {
                if (dialog.layer)
                    dialog.layer.showOnMap = checked
            }
        }
        SectionRule {}
        RowLayout {
            Layout.fillWidth: true
            Kirigami.Icon {
                source: Qt.resolvedUrl("drawer-configure-light.svg")
                color: Kirigami.Theme.textColor
                isMask: true
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
            }
            ColumnLayout {
                Layout.fillWidth: true
                QQC.Label {
                    text: qsTr("Tile cache")
                }
                QQC.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Kirigami.Theme.disabledTextColor
                    text: qsTr("Tile cache: %1 / %2 KiB (memory only)")
                          .arg(Math.ceil((dialog.layer?.cacheBytes ?? 0) / 1024))
                          .arg(Math.ceil((dialog.layer?.cacheLimit ?? 0) / 1024))
                }
            }
            QQC.Button {
                objectName: dialog.panoramax ? "clearPanoramaxCache" : "clearMapillaryCache"
                text: dialog.compactLayout ? qsTr("Reload") : qsTr("Clear tile cache")
                flat: dialog.compactLayout
                enabled: dialog.layer !== null
                onClicked: dialog.layer.clearCache()
            }
        }
        SectionRule {}
        Kirigami.Heading {
            level: 4
            text: qsTr("Filter")
            Accessible.role: Accessible.Heading
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Filter images by date or type.")
        }
        RowLayout {
            Kirigami.Icon {
                source: "view-calendar"
                color: Kirigami.Theme.textColor
                isMask: true
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
            }
            QQC.Label {
                text: qsTr("Date")
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: dialog.compactLayout ? 2 : 1
            columnSpacing: Kirigami.Units.largeSpacing
            RowLayout {
                Layout.fillWidth: true
                QQC.TextField {
                    id: fromDate
                    objectName: dialog.panoramax ? "panoramaxFrom" : "mapillaryFrom"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    placeholderText: qsTr("From")
                    Accessible.name: qsTr("From (YYYY-MM-DD)")
                    maximumLength: 10
                    inputMethodHints: Qt.ImhDate
                }
                QQC.ToolButton {
                    objectName: dialog.panoramax ? "pickPanoramaxFrom" : "pickMapillaryFrom"
                    text: qsTr("From date")
                    display: QQC.AbstractButton.IconOnly
                    icon.name: "go-down"
                    onClicked: datePicker.pick(true)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.TextField {
                    id: throughDate
                    objectName: dialog.panoramax ? "panoramaxThrough" : "mapillaryThrough"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    placeholderText: qsTr("To")
                    Accessible.name: qsTr("Through (YYYY-MM-DD)")
                    maximumLength: 10
                    inputMethodHints: Qt.ImhDate
                }
                QQC.ToolButton {
                    objectName: dialog.panoramax ? "pickPanoramaxThrough" : "pickMapillaryThrough"
                    text: qsTr("Through date")
                    display: QQC.AbstractButton.IconOnly
                    icon.name: "go-down"
                    onClicked: datePicker.pick(false)
                }
            }
        }
        FilterSwitch {
            id: panorama
            objectName: dialog.panoramax ? "panoramaxPanoramasOnly" : "mapillaryPanoramasOnly"
            text: qsTr("Display only 360° images")
        }
        QQC.Label {
            visible: dialog.panoramax
            text: qsTr("Contributor name or account ID")
        }
        QQC.TextField {
            id: contributor
            objectName: "panoramaxContributor"
            visible: dialog.panoramax
            Layout.fillWidth: true
            maximumLength: 256
            onTextEdited: {
                dialog.contributorUnresolved = false
                dialog.selectedContributorId = ""
                dialog.selectedContributorLabel = ""
                lookupDelay.stop()
                dialog.layer.cancelContributorLookup()
                if (text.trim().length > 0) lookupDelay.restart()
            }
        }
        QQC.Button {
            objectName: "lookupPanoramaxContributor"
            visible: dialog.panoramax
            enabled: !!dialog.layer && contributor.text.trim().length > 0 && !dialog.layer.contributorLookupLoading
            text: dialog.layer?.contributorLookupLoading ? qsTr("Searching…") : qsTr("Find contributor")
            onClicked: {
                lookupDelay.stop()
                dialog.layer.lookupContributor(contributor.text)
            }
        }
        QQC.Button {
            objectName: "selectPanoramaxContributor"
            visible: dialog.panoramax && !!dialog.layer?.contributorLookupId
            Layout.fillWidth: true
            text: dialog.layer?.contributorLookupLabel ?? ""
            onClicked: {
                lookupDelay.stop()
                dialog.selectedContributorId = dialog.layer.contributorLookupId
                dialog.selectedContributorLabel = dialog.layer.contributorLookupLabel
                contributor.text = dialog.selectedContributorLabel
                dialog.contributorUnresolved = false
                dialog.layer.cancelContributorLookup()
            }
        }
        QQC.Label {
            objectName: "panoramaxContributorLookupError"
            visible: dialog.panoramax && !!dialog.layer?.contributorLookupError
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: dialog.layer?.contributorLookupError ?? ""
        }
        QQC.Label {
            objectName: "panoramaxContributorUnresolved"
            visible: dialog.panoramax && dialog.contributorUnresolved
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Choose a contributor from the search results before applying.")
        }
        QQC.Label {
            id: filterError
            objectName: dialog.panoramax ? "panoramaxFilterError" : "mapillaryFilterError"
            Layout.fillWidth: true
            visible: false
            wrapMode: Text.Wrap
            text: qsTr("Enter valid dates with the start on or before the end.")
        }
      }
    }

    footer: RowLayout {
        QQC.Button {
            objectName: dialog.panoramax ? "clearPanoramaxFilters" : "clearMapillaryFilters"
            text: dialog.compactLayout ? qsTr("Reset") : qsTr("Clear filters")
            Layout.leftMargin: Kirigami.Units.largeSpacing
            flat: dialog.compactLayout
            enabled: dialog.layer !== null
            onClicked: {
                lookupDelay.stop()
                fromDate.text = ""
                throughDate.text = ""
                panorama.checked = false
                contributor.text = ""
                dialog.selectedContributorId = ""
                dialog.selectedContributorLabel = ""
                dialog.contributorUnresolved = false
                if (dialog.panoramax)
                    dialog.layer.cancelContributorLookup()
                filterError.visible = false
                dialog.layer.setFilters(new Date(NaN), new Date(NaN), false)
                if (dialog.panoramax)
                    dialog.layer.setContributor("")
            }
        }
        Item { Layout.fillWidth: true }
        QQC.Button {
            text: qsTr("Close")
            flat: dialog.compactLayout
            onClicked: dialog.close()
        }
        QQC.Button {
            objectName: dialog.panoramax ? "applyPanoramaxFilters" : "applyMapillaryFilters"
            text: dialog.compactLayout ? qsTr("Apply") : qsTr("Apply filters")
            Layout.rightMargin: Kirigami.Units.largeSpacing
            enabled: dialog.layer !== null
            onClicked: {
                lookupDelay.stop()
                if (dialog.panoramax && contributor.text.trim()
                        && (!dialog.selectedContributorId
                            || contributor.text.trim() !== (dialog.selectedContributorLabel || dialog.selectedContributorId).trim())) {
                    dialog.contributorUnresolved = true
                    settingsFlick.contentY = Math.max(0, settingsFlick.contentHeight - settingsFlick.height)
                    return
                }
                const from = dialog.toDate(fromDate.text)
                const through = dialog.toDate(throughDate.text)
                if ((!from && fromDate.text) || (!through && throughDate.text)
                        || !dialog.layer.setFilters(from ?? new Date(NaN), through ?? new Date(NaN), panorama.checked)) {
                    filterError.visible = true
                    settingsFlick.contentY = Math.max(0, settingsFlick.contentHeight - settingsFlick.height)
                    return
                }
                if (dialog.panoramax)
                    dialog.layer.setContributorWithLabel(contributor.text.trim() ? dialog.selectedContributorId : "",
                                                         contributor.text.trim() ? dialog.selectedContributorLabel : "")
                dialog.close()
            }
        }
    }
}

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "travelGuidePage"
    title: qsTr("Travel guides")

    required property TravelGuide guide
    property MapDownloads downloads: null
    required property point mapCenter
    property bool compactLayout: false
    property var travelResources: ({ status: "", items: [] })
    readonly property string emptySearchMessage: searchField.text.trim().length === 1
        ? qsTr("Enter at least two characters")
        : searchField.text.trim().length ? qsTr("No matching articles") : qsTr("No nearby articles")
    property alias selectedTab: tabs.currentIndex
    property alias searchText: searchField.text
    signal closeRequested
    signal articleChosen(var article)
    signal savedArticleRemoved(var article)

    Binding on globalToolBarStyle {
        when: page.compactLayout
        value: Kirigami.ApplicationHeaderStyle.ToolBar
    }

    function searchFor(query: string) {
        tabs.currentIndex = 0
        if (searchField.text === query)
            refresh()
        else
            searchField.text = query
    }

    function refresh() {
        if (!searchField)
            return
        if (tabs.currentIndex === 0)
            guide.search(searchField.text, mapCenter)
        else
            guide.cancel()
    }

    function refreshResources() {
        travelResources = downloads ? downloads.neededTravelMaps(guide.saved)
                                    : ({ status: "unavailable", items: [] })
    }

    actions: [
        Kirigami.Action {
            objectName: "closeTravelGuide"
            text: qsTr("Back to map")
            icon.name: "go-previous"
            visible: !page.compactLayout
            onTriggered: page.closeRequested()
        },
        Kirigami.Action {
            objectName: "travelBookOptionsAction"
            text: page.compactLayout ? qsTr("Options") : qsTr("Travel books")
            icon.name: page.compactLayout ? "" : "bookmarks-organize"
            onTriggered: booksDialog.open()
        }
    ]

    component TravelTab: QQC.TabButton {
        id: tab
        display: page.compactLayout ? QQC.AbstractButton.TextUnderIcon : QQC.AbstractButton.TextOnly
        Binding on implicitHeight {
            when: page.compactLayout
            value: Math.max(tab.contentItem.implicitHeight + tab.topPadding + tab.bottomPadding,
                            Kirigami.Units.gridUnit * 3.5)
        }
        font.bold: page.compactLayout && checked
        icon.width: Kirigami.Units.iconSizes.smallMedium
        icon.height: Kirigami.Units.iconSizes.smallMedium
        icon.color: page.compactLayout && checked ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor
        palette.buttonText: icon.color
    }

    readonly property QQC.TabBar navigation: QQC.TabBar {
        id: tabs
        parent: page.compactLayout ? phoneNavigation : desktopNavigation
        Layout.fillWidth: true
        Layout.maximumWidth: page.compactLayout ? Kirigami.Units.gridUnit * 22 : Infinity
        Layout.alignment: Qt.AlignHCenter
        position: page.compactLayout ? QQC.TabBar.Footer : QQC.TabBar.Header
        onCurrentIndexChanged: page.refresh()
        TravelTab {
            objectName: "travelExploreTab"
            text: qsTr("Explore")
            icon.name: page.compactLayout ? "compass" : ""
        }
        TravelTab {
            objectName: "travelSavedTab"
            text: page.compactLayout ? qsTr("Bookmarked articles") : qsTr("Saved")
            icon.name: page.compactLayout ? "bookmark-new" : ""
        }
    }

    header: ColumnLayout {
        ColumnLayout {
            id: desktopNavigation
            Layout.fillWidth: true
            visible: !page.compactLayout
        }
        ClearableSearchField {
            id: searchField
            objectName: "travelQuery"
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            visible: tabs.currentIndex === 0 && page.guide.books.length > 0
            placeholderText: qsTr("Search travel guides")
            onTextChanged: page.refresh()
        }
    }

    footer: QQC.Control {
        id: phoneNavigationBar
        visible: page.compactLayout
        Kirigami.Theme.colorSet: Kirigami.Theme.Header
        Kirigami.Theme.inherit: false
        background: Rectangle { color: Kirigami.Theme.backgroundColor }
        contentItem: ColumnLayout {
            id: phoneNavigation
            spacing: 0
        }
    }

    ListView {
        id: list
        model: tabs.currentIndex === 0 ? page.guide.results : page.guide.saved
        header: ColumnLayout {
            width: list.width
            height: visible ? implicitHeight : 0
            visible: tabs.currentIndex === 0
                && (page.guide.saved.length > 0 || (page.compactLayout && !page.guide.books.length))
            QQC.Frame {
                visible: page.compactLayout && page.guide.books.length === 0
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                padding: Kirigami.Units.largeSpacing

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.largeSpacing
                    RowLayout {
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 3
                            text: qsTr("No travel books")
                            wrapMode: Text.Wrap
                        }
                        Kirigami.Icon {
                            source: "document-open"
                            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                            Layout.preferredHeight: Layout.preferredWidth
                        }
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        text: qsTr("Open a Wikivoyage travel book to read guides offline.")
                        wrapMode: Text.Wrap
                    }
                    QQC.Button {
                        objectName: "travelOpenBooks"
                        Layout.fillWidth: true
                        text: qsTr("Open travel books…")
                        onClicked: picker.open()
                    }
                }
            }
            Kirigami.Heading {
                visible: page.guide.saved.length > 0 && page.travelResources.items.length > 0
                text: qsTr("Maps for saved destinations")
                level: 2
            }
            QQC.Label {
                objectName: "travelResourcesStatus"
                Layout.fillWidth: true
                visible: page.guide.saved.length > 0 && page.travelResources.status !== "ready"
                wrapMode: Text.Wrap
                text: page.travelResources.status === "regions" ? qsTr("Region boundaries are unavailable; maps for saved destinations cannot be discovered.")
                    : page.travelResources.status === "catalog" ? qsTr("Load the map catalog to find maps for saved destinations.")
                    : page.travelResources.status === "partial" ? qsTr("Some saved destinations have no matching regional map or Wikipedia download.")
                    : qsTr("Map downloads are unavailable.")
            }
            QQC.Button {
                objectName: "refreshTravelResources"
                visible: page.guide.saved.length > 0 && page.downloads && page.travelResources.status === "catalog"
                enabled: page.downloads && !page.downloads.activity.length
                text: qsTr("Load map catalog")
                onClicked: page.downloads.refresh()
            }
            QQC.Label {
                objectName: "travelResourcesError"
                Layout.fillWidth: true
                visible: page.guide.saved.length > 0 && page.downloads && page.downloads.error.length > 0
                text: page.downloads ? page.downloads.error : ""
                wrapMode: Text.Wrap
            }
            Repeater {
                model: page.travelResources.items
                delegate: QQC.Button {
                    required property var modelData
                    required property int index
                    objectName: "travelNeededMap" + index
                    Layout.fillWidth: true
                    enabled: page.downloads && !page.downloads.activity.length
                    text: qsTr("Download %1 — %2").arg(modelData.title).arg(modelData.type)
                    onClicked: page.downloads.download(modelData.archiveName)
                }
            }
            QQC.Label {
                objectName: "travelSearchFeedback"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                visible: page.guide.saved.length > 0 && list.count === 0 && !page.guide.busy
                    && page.guide.books.length > 0
                text: page.emptySearchMessage
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
        }
        delegate: QQC.ItemDelegate {
            id: row
            required property var modelData
            required property int index
            objectName: "travelResult" + index
            width: ListView.view.width
            text: modelData.title
            icon.name: "help-contents"
            contentItem: RowLayout {
                ColumnLayout {
                    Layout.fillWidth: true
                    QQC.Label {
                        Layout.fillWidth: true
                        text: row.modelData.title
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: row.modelData.parent
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                }
                QQC.ToolButton {
                    objectName: "removeSavedTravelArticle" + row.index
                    visible: tabs.currentIndex === 1
                    icon.name: "bookmark-remove"
                    Accessible.name: qsTr("Remove from saved articles")
                    onClicked: {
                        const article = row.modelData
                        page.guide.setSaved(article, false)
                        page.savedArticleRemoved(article)
                    }
                }
            }
            onClicked: page.articleChosen(modelData)
        }

        Kirigami.PlaceholderMessage {
            objectName: "travelEmptyResults"
            parent: list
            anchors.centerIn: parent
            width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
            visible: list.count === 0 && (tabs.currentIndex === 1
                || (!page.guide.busy && !page.guide.saved.length
                    && (!page.compactLayout || page.guide.books.length > 0)))
            text: tabs.currentIndex === 1 ? qsTr("No saved articles")
                : !page.guide.books.length ? qsTr("No travel books")
                : page.emptySearchMessage
            explanation: tabs.currentIndex === 0 && !page.guide.books.length
                ? qsTr("Open a Wikivoyage travel book to read guides offline.") : ""
            helpfulAction: tabs.currentIndex === 0 && !page.guide.books.length ? openBooksAction : null
        }

        Kirigami.Action {
            id: openBooksAction
            text: qsTr("Open travel books…")
            onTriggered: picker.open()
        }
    }

    QQC.BusyIndicator {
        anchors.centerIn: parent
        visible: tabs.currentIndex === 0 && page.guide.busy
        running: visible
    }

    Kirigami.Dialog {
        id: booksDialog
        objectName: "travelBooksDialog"
        title: page.compactLayout ? qsTr("Options") : qsTr("Travel books")
        parent: page.compactLayout ? QQC.Overlay.overlay : page
        preferredWidth: page.compactLayout ? parent.width : -1
        y: page.compactLayout ? parent.height - height : Math.round((parent.height - height) / 2)
        standardButtons: Kirigami.Dialog.Close
        padding: Kirigami.Units.largeSpacing
        ColumnLayout {
            Repeater {
                model: page.guide.books
                RowLayout {
                    id: book
                    required property url modelData
                    Layout.fillWidth: true
                    QQC.Label {
                        Layout.fillWidth: true
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                        text: decodeURIComponent(book.modelData.toString().split("/").pop())
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                    }
                    QQC.ToolButton {
                        icon.name: "list-remove"
                        Accessible.name: qsTr("Remove travel book")
                        onClicked: page.guide.removeBook(book.modelData)
                    }
                }
            }
            QQC.Button {
                objectName: "travelPickBook"
                Layout.fillWidth: page.compactLayout
                text: qsTr("Open travel books…")
                icon.name: "document-open"
                onClicked: picker.open()
            }
        }
    }

    FileDialog {
        id: picker
        title: qsTr("Open Wikivoyage travel books")
        nameFilters: [qsTr("Wikivoyage travel books (*.travel.obf)")]
        fileMode: FileDialog.OpenFiles
        onAccepted: {
            const errors = []
            for (const book of selectedFiles) {
                if (!page.guide.addBook(book))
                    errors.push(page.guide.error)
            }
            if (errors.length)
                Kirigami.ApplicationWindow.window.showPassiveNotification(errors.join("\n"))
        }
    }

    Connections {
        target: page.guide
        function onBooksChanged() { page.refresh() }
        function onSavedChanged() { page.refreshResources() }
    }
    Connections {
        target: page.downloads
        function onModelReset() { page.refreshResources() }
        function onStateChanged() { page.refreshResources() }
        function onRegionChanged() { page.refreshResources() }
    }
    Component.onCompleted: { refresh(); refreshResources() }
    Component.onDestruction: guide?.cancel()
}

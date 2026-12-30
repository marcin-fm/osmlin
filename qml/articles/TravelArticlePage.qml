pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "travelArticlePage"
    required property TravelGuide guide
    required property var article
    property bool wikipediaDownloadsAvailable: false
    property string language: article.languages[0]
    property bool returnsToArticle: false
    property real restoredScrollY: -1
    property string initialSection: ""
    property string pendingSection: ""
    property string pendingSectionArticle: ""
    property string pendingSectionLanguage: ""
    property var linkedPositionToRestore: null
    property var settlingImages: []
    readonly property var translation: article.translations[language]
    readonly property var sections: translation.sections || []
    readonly property bool saved: guide.saved.some(entry => entry.id === article.id)
    property string resolvingLink: ""
    property string loadingTrackLanguage: ""
    property var pendingGeoTarget: null
    signal closeRequested
    signal mapRequested(point location, string title, string detail)
    signal parentRequested(string title)
    signal linkedArticleRequested(var article, string section, string language)
    signal linkedLocationRequested(var target)
    signal linkedWikipediaRequested(point location, string title, string reference)
    signal linkedTrackRequested(string title)
    signal linkedWaypointRequested(var target, string title)
    signal wikipediaDownloadRequested(point location, string title)
    signal mapDownloadRequested(point location, string title)

    title: translation.title
    function captureLinkedPosition() {
        let index = -1
        let offset = 0
        for (let i = 0; i < sectionItems.count; ++i) {
            const section = sectionItems.itemAt(i)
            if (!section)
                continue
            const top = section.mapToItem(flickable.contentItem, 0, 0).y
            if (top > flickable.contentY)
                break
            index = i
            offset = flickable.contentY - top
        }
        return { index, offset, position: flickable.contentY, articleId: article.id, language }
    }
    function restoreLinkedPosition(position) {
        linkedPositionToRestore = position
        settlingImages = []
        for (let i = 0; i < articleImages.count; ++i) {
            const image = articleImages.itemAt(i)
            if (image && image.loading)
                settlingImages.push(image)
        }
        if (visible)
            Qt.callLater(() => page.applyLinkedPosition())
    }
    function applyLinkedPosition() {
        const saved = linkedPositionToRestore
        if (!saved || !visible || flickable.moving)
            return
        if (saved.articleId !== article.id || saved.language !== language) {
            linkedPositionToRestore = null
            return
        }
        const section = saved.index >= 0 ? sectionItems.itemAt(saved.index) : null
        if (saved.index >= 0 && (!section || section.height <= 0))
            return
        const target = section ? section.mapToItem(flickable.contentItem, 0, 0).y + saved.offset
                               : saved.position
        const maximum = flickable.originY + Math.max(0, flickable.contentHeight - flickable.height)
        flickable.contentY = Math.max(flickable.originY, Math.min(target, maximum))
        if (!settlingImages.some(image => image && image.loading))
            linkedPositionToRestore = null
    }
    onVisibleChanged: {
        if (!visible)
            linkedPositionToRestore = null
        else if (linkedPositionToRestore)
            Qt.callLater(() => page.applyLinkedPosition())
    }
    Connections {
        target: page.flickable
        function onMovementStarted() { page.linkedPositionToRestore = null }
        function onContentHeightChanged() {
            if (page.visible && page.linkedPositionToRestore)
                Qt.callLater(() => page.applyLinkedPosition())
        }
    }
    Component.onCompleted: {
        if (restoredScrollY >= 0)
            Qt.callLater(() => page.flickable.contentY = restoredScrollY)
        else if (initialSection) {
            scheduleSection(initialSection)
            initialSection = ""
        }
    }
    onArticleChanged: cancelSection()
    onLanguageChanged: cancelSection()
    onCloseRequested: cancelSection()
    onRestoredScrollYChanged: {
        if (restoredScrollY >= 0)
            cancelSection()
    }

    function cancelSection() {
        sectionScroll.stop()
        pendingSection = ""
    }

    function scheduleSection(section) {
        cancelSection()
        if (!section)
            return
        pendingSection = section
        pendingSectionArticle = article.id
        pendingSectionLanguage = language
        sectionScroll.restart()
    }

    Timer {
        id: sectionScroll
        interval: 100
        onTriggered: {
            const section = page.pendingSection
            const matches = page.article.id === page.pendingSectionArticle
                && page.language === page.pendingSectionLanguage
            page.cancelSection()
            if (matches)
                page.showSection(section)
        }
    }
    Connections {
        target: page.flickable
        function onContentHeightChanged() {
            if (page.pendingSection)
                sectionScroll.restart()
        }
        function onMovementStarted() {
            page.cancelSection()
        }
    }

    function showSection(fragment) {
        let heading = fragment.replace(/_/g, " ")
        try {
            heading = decodeURIComponent(heading).replace(/_/g, " ")
        } catch (error) {
            return
        }
        const index = sections.findIndex(section => section.heading === heading)
        if (index >= 0)
            contents.showSection(index)
    }
    actions: [
        Kirigami.Action {
            objectName: "closeTravelArticle"
            text: page.returnsToArticle ? qsTr("Back to article") : qsTr("Back to travel guides")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        },
        Kirigami.Action {
            objectName: "showTravelArticleOnMap"
            text: qsTr("Show on map")
            icon.name: "map-globe"
            onTriggered: page.mapRequested(page.article.location, page.translation.title, page.translation.parent)
        }
    ]
    Connections {
        target: page.guide
        function onArticleLinkResolved(url, article) {
            if (page.resolvingLink === "" || (url.toString() !== "" && page.resolvingLink !== url.toString()))
                return
            page.resolvingLink = ""
            page.cancelSection()
            if (article.id !== undefined) {
                const link = url.toString()
                const separator = link.indexOf("#")
                const section = separator < 0 ? "" : link.substring(separator + 1)
                const host = link.match(/^https?:\/\/([^.]+)/i)
                const targetLanguage = host && article.translations[host[1]]
                    ? host[1] : article.languages[0]
                if (article.id !== page.article.id)
                    page.linkedArticleRequested(article, section, targetLanguage)
                else if (section) {
                    if (page.language !== targetLanguage)
                        page.language = targetLanguage
                    page.scheduleSection(section)
                }
            } else if (url.toString() !== "") {
                externalLink.targetUrl = url
                externalLink.open()
            }
        }
        function onArticleTrackLoaded(id, language, available) {
            if (id !== page.article.id || language !== page.loadingTrackLanguage)
                return
            page.loadingTrackLanguage = ""
            if (page.pendingGeoTarget !== null) {
                const target = page.pendingGeoTarget
                page.pendingGeoTarget = null
                const waypoint = available ? page.guide.articleTrackWaypoint(target.location) : ({})
                if (waypoint.location !== undefined)
                    page.linkedWaypointRequested(waypoint, page.article.translations[language].title)
                else
                    page.linkedLocationRequested(target)
            } else if (available)
                page.linkedTrackRequested(page.article.translations[language].title)
            else
                applicationWindow().showPassiveNotification(qsTr("No GPX data for this article."))
        }
    }
    QQC.Dialog {
        id: externalLink
        objectName: "travelExternalLink"
        property url targetUrl
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width, Kirigami.Units.gridUnit * 24)
        modal: true
        title: qsTr("Open in browser?")
        standardButtons: QQC.Dialog.Open | QQC.Dialog.Cancel
        onAccepted: Qt.openUrlExternally(targetUrl)
        contentItem: QQC.Label {
            text: externalLink.targetUrl.toString()
            wrapMode: Text.WrapAnywhere
            textFormat: Text.PlainText
        }
    }
    ColumnLayout {
        QQC.ComboBox {
            objectName: "travelLanguage"
            Layout.fillWidth: true
            Accessible.name: qsTr("Article language")
            visible: model.length > 1
            model: page.article.languages
            currentIndex: model.indexOf(page.language)
            onActivated: {
                page.language = currentText
                page.flickable.contentY = page.flickable.originY
            }
        }
        QQC.Button {
            objectName: "saveTravelArticle"
            text: page.saved ? qsTr("Remove from saved articles") : qsTr("Save article")
            icon.name: page.saved ? "bookmark-remove" : "bookmark-new"
            onClicked: page.guide.setSaved(page.article, !page.saved)
        }
        QQC.Button {
            objectName: "travelArticleParent"
            Layout.fillWidth: true
            visible: text.length > 0
            icon.name: "go-up"
            text: page.translation.parent
            onClicked: page.parentRequested(text)
        }
        QQC.Button {
            objectName: "showTravelArticleTrack"
            visible: !!page.article.book || !!(page.article.savedTracks && page.article.savedTracks[page.language])
            enabled: page.loadingTrackLanguage === ""
            text: qsTr("Open GPX track")
            icon.name: "map-globe"
            onClicked: {
                if (page.guide.loadArticleTrack(page.article, page.language))
                    page.loadingTrackLanguage = page.language
                else
                    applicationWindow().showPassiveNotification(qsTr("Could not load the article GPX."))
            }
        }
        QQC.Button {
            objectName: "downloadTravelArticleMap"
            visible: page.wikipediaDownloadsAvailable
            text: qsTr("Find regional map")
            icon.name: "folder-download"
            onClicked: page.mapDownloadRequested(page.article.location, page.translation.title)
        }
        QQC.Button {
            objectName: "downloadTravelArticleWikipedia"
            visible: page.wikipediaDownloadsAvailable
            text: qsTr("Find regional Wikipedia map")
            icon.name: "folder-download"
            onClicked: page.wikipediaDownloadRequested(page.article.location, page.translation.title)
        }
        QQC.Label {
            objectName: "travelArticleMediaUnavailable"
            Layout.fillWidth: true
            visible: (page.translation.imageCount || 0) > (page.translation.images || []).length
            text: qsTr("Some article images are not available offline.")
            wrapMode: Text.Wrap
        }
        QQC.ComboBox {
            objectName: "travelImagePolicy"
            Layout.fillWidth: true
            Accessible.name: qsTr("Article image downloads")
            model: [qsTr("Images off"), qsTr("Images on"), qsTr("Images on Wi-Fi")]
            currentIndex: page.guide.imageDownloadPolicy
            onActivated: page.guide.imageDownloadPolicy = currentIndex
        }
        Repeater {
            id: articleImages
            model: page.translation.images || []
            delegate: ArticleImageDelegate {
                required property var modelData
                guide: page.guide
                imageData: modelData
                imageObjectName: "travelArticleImage"
                unavailableObjectName: "travelImageUnavailable"
                genericImageName: qsTr("Article image")
                unavailableImageText: modelData.alt ? qsTr("Image unavailable: %1").arg(modelData.alt)
                                                    : qsTr("Image unavailable")
                onLoadingMayHaveChanged: {
                    if (page.linkedPositionToRestore)
                        Qt.callLater(() => Qt.callLater(() => page.applyLinkedPosition()))
                }
            }
        }
        QQC.Label {
            objectName: "travelArticleBody"
            Layout.fillWidth: true
            visible: !page.sections.length
            text: page.translation.body
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        QQC.Button {
            objectName: "travelArticleContents"
            visible: page.sections.length > 0
            text: qsTr("Contents")
            icon.name: "view-list-text"
            onClicked: contents.open()
        }
        Repeater {
            id: sectionItems
            model: page.sections
            delegate: ColumnLayout {
                id: sectionView
                required property var modelData
                required property int index
                objectName: "travelArticleSection" + index
                Layout.fillWidth: true
                Kirigami.Heading {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: sectionView.modelData.heading
                    level: Math.max(1, Math.min(5, sectionView.modelData.level))
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: sectionView.modelData.body
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }
        Repeater {
            model: page.translation.links || []
            delegate: QQC.Button {
                required property var modelData
                required property int index
                objectName: "travelArticleLink" + index
                Layout.fillWidth: true
                enabled: page.resolvingLink === "" && page.loadingTrackLanguage === ""
                text: modelData.text
                icon.name: "internet-services"
                onClicked: {
                    page.cancelSection()
                    const target = page.guide.linkTarget(modelData.url)
                    if (target.location !== undefined) {
                        if (!target.query.length && page.guide.loadArticleTrack(page.article, page.language)) {
                            page.pendingGeoTarget = target
                            page.loadingTrackLanguage = page.language
                        } else {
                            page.linkedLocationRequested(target)
                        }
                    } else if (target.wikiTitle !== undefined) {
                        page.linkedWikipediaRequested(page.article.location, target.wikiTitle, modelData.url)
                    } else {
                        page.resolvingLink = modelData.url
                        page.guide.resolveArticleLink(modelData.url)
                    }
                }
            }
        }
    }
    ArticleOutline {
        id: contents
        objectName: "travelArticleOutline"
        title: qsTr("Contents")
        sections: page.sections
        sectionRepeater: sectionItems
        scrollView: page.flickable
        headingObjectNamePrefix: "travelArticleHeading"
        onSectionChosen: page.cancelSection()
    }
}

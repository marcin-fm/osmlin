import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: workflow
    objectName: "articleReturnWorkflow"
    anchors.fill: parent
    z: 51

    required property var layers
    required property var guide
    required property var downloads
    required property var tracks
    required property var mapView
    required property bool compactLayout
    required property var drawerIconSource
    required property bool statusMessageVisible
    required property real statusMessageY
    required property real statusMessageHeight
    required property real topActionsBottom
    required property real compassBottom
    signal savedPlaceRequested(var location, string title, string detail)
    signal geoLinkRequested(var target)
    signal wikipediaDownloadsRequested(var location, string title)
    signal mapDownloadsRequested()
    signal trackOverviewRequested(int row, string title, var travelContext)
    signal notificationRequested(string message)
    signal articleRemoved(string message, string action, var undo)
    signal dismissPlaceRequested()
    property var travelContext: null
    property var wikipediaContext: null
    readonly property bool available: travelContext !== null || wikipediaContext !== null
    readonly property alias guideAction: guideAction

    Kirigami.Action {
        id: guideAction
        objectName: "travelGuideAction"
        text: qsTranslate("Main", "Travel guides")
        icon.name: workflow.compactLayout ? "" : "help-contents"
        icon.source: workflow.drawerIconSource("travel")
        visible: workflow.guide !== null
        onTriggered: workflow.openGuide()
    }

    QQC.Button {
        objectName: "returnToTravelArticle"
        y: Math.max(workflow.topActionsBottom, workflow.compassBottom,
                    workflow.statusMessageVisible ? workflow.statusMessageY + workflow.statusMessageHeight : 0)
           + Kirigami.Units.largeSpacing
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.margins: Kirigami.Units.largeSpacing
        width: Math.min(implicitWidth, parent.width - 2 * Kirigami.Units.largeSpacing)
        visible: workflow.available
        text: workflow.wikipediaContext
              ? qsTranslate("Main", "Return to Wikipedia article")
              : qsTranslate("Main", "Return to travel article")
        icon.name: "go-previous"
        onClicked: {
            workflow.dismissPlaceRequested()
            workflow.returnToArticle(workflow.downloads !== null)
        }
    }

    function openGuide() {
        if (guide)
            layers.push(guidePage)
    }

    function openWikipedia(location, title, reference, context = null) {
        layers.push(wikiPageComponent,
            {placeName: title, location, downloadsAvailable: downloads !== null, travelContext: context})
        mapView.wikipediaLookup.lookup(location, title, reference)
    }

    readonly property Component guidePage: Component {
        TravelGuidePage {
            id: guides
            property var returnContext: null
            guide: workflow.guide
            downloads: workflow.downloads
            mapCenter: workflow.mapView.center
            compactLayout: workflow.compactLayout
            onCloseRequested: workflow.layers.pop()
            onArticleChosen: article => workflow.layers.push(workflow.articlePage, {article: article, guides: guides})
            onSavedArticleRemoved: article => workflow.articleRemoved(
                qsTranslate("Main", "Article removed"), qsTranslate("Main", "Undo"),
                () => workflow.guide.setSaved(article, true))
            Component.onCompleted: {
                if (returnContext) {
                    const context = returnContext
                    returnContext = null
                    workflow.restoreGuide(guides, context)
                }
            }
        }
    }

    readonly property Component articlePage: Component {
        TravelArticlePage {
            id: article
            required property TravelGuidePage guides
            property var linkedReturnPage: null
            property var linkedReturnPosition: null
            guide: workflow.guide
            wikipediaDownloadsAvailable: workflow.downloads !== null
            onCloseRequested: {
                const source = linkedReturnPage
                const position = linkedReturnPosition
                linkedReturnPage = null
                linkedReturnPosition = null
                workflow.layers.pop()
                if (source && position)
                    source.restoreLinkedPosition(position)
            }
            onMapRequested: (location, title, detail) => {
                workflow.rememberTravel()
                workflow.savedPlaceRequested(location, title, detail)
            }
            onWikipediaDownloadRequested: (location, title) => workflow.wikipediaDownloadsRequested(location, title)
            onMapDownloadRequested: (location, title) => {
                workflow.downloads.selectStandardMapAt(location, title)
                workflow.mapDownloadsRequested()
            }
            onLinkedArticleRequested: (entry, section, language) => {
                const position = article.captureLinkedPosition()
                const child = workflow.layers.push(workflow.articlePage,
                    {article: entry, guides: article.guides, returnsToArticle: true,
                     initialSection: section, language: language})
                if (child) {
                    child.linkedReturnPage = article
                    child.linkedReturnPosition = position
                }
            }
            onLinkedLocationRequested: target => {
                workflow.rememberTravel()
                workflow.geoLinkRequested(target)
            }
            onLinkedWaypointRequested: (target, title) => {
                workflow.rememberTravel()
                const row = workflow.guide.saveArticleTrack(workflow.tracks, title)
                if (row < 0 || !workflow.tracks.setShown(row, true)) {
                    workflow.notificationRequested(qsTranslate("Main", "Could not save the article GPX."))
                    workflow.cancelTravel()
                    return
                }
                workflow.geoLinkRequested(target)
            }
            onLinkedWikipediaRequested: (location, title, reference) =>
                workflow.openWikipedia(location, title, reference, workflow.capture())
            onLinkedTrackRequested: title => {
                const row = workflow.guide.saveArticleTrack(workflow.tracks, title)
                if (row < 0) {
                    workflow.notificationRequested(qsTranslate("Main", "Could not save the article GPX."))
                    return
                }
                workflow.trackOverviewRequested(row, title, workflow.capture())
            }
            onParentRequested: title => {
                article.guides.searchFor(title)
                workflow.layers.pop(article.guides)
            }
        }
    }

    readonly property Component wikiPageComponent: Component {
        WikiArticlePage {
            id: wiki
            property var travelContext: null
            guide: workflow.guide
            onCloseRequested: {
                const travel = wiki.snapshot ? wiki.travelContext : null
                workflow.layers.pop()
                if (travel)
                    workflow.layers.push(workflow.guidePage, {returnContext: travel})
            }
            onLinkedArticleRequested: (title, reference) =>
                workflow.mapView.wikipediaLookup.lookup(wiki.location, title, reference)
            onLinkLookupCancelled: workflow.mapView.wikipediaLookup.cancel()
            onLinkedLocationRequested: target => {
                workflow.rememberWikipedia(wiki)
                workflow.geoLinkRequested(target)
            }
            onDownloadRequested: {
                const location = wiki.location
                const title = wiki.placeName
                workflow.layers.pop()
                workflow.wikipediaDownloadsRequested(location, title)
            }
            Connections {
                target: workflow.mapView.wikipediaLookup
                function onLoaded(language, translations) {
                    wiki.showArticle(language, translations)
                }
            }
            Component.onDestruction: workflow.mapView.wikipediaLookup.cancel()
        }
    }

    function capture() {
        let guide = null
        const articles = []
        for (let i = 1; i < layers.depth; ++i) {
            const page = layers.get(i)
            if (page.objectName === "travelGuidePage") {
                guide = {tab: page.selectedTab, query: page.searchText}
                articles.length = 0
            } else if (guide && page.objectName === "travelArticlePage") {
                articles.push({article: page.article, language: page.language,
                               scrollY: page.flickable.contentY})
            }
        }
        return guide && articles.length ? {guide: guide, articles: articles} : null
    }

    function rememberTravel() {
        travelContext = capture()
    }

    function cancelTravel() {
        travelContext = null
    }

    function rememberWikipedia(page) {
        travelContext = null
        wikipediaContext = {
            placeName: page.placeName,
            location: Qt.point(page.location.x, page.location.y),
            travelContext: page.travelContext,
            snapshot: page.currentSnapshot()
        }
    }

    function restoreGuide(guides, context) {
        if (context.guide) {
            guides.selectedTab = context.guide.tab
            guides.searchText = context.guide.query
        }
        const articles = context.articles || [context]
        Qt.callLater(() => {
            for (const [index, entry] of articles.entries())
                workflow.layers.push(workflow.articlePage,
                    {article: entry.article, language: entry.language, guides: guides,
                     restoredScrollY: entry.scrollY ?? -1, returnsToArticle: index > 0})
        })
    }

    function returnToArticle(downloadsAvailable) {
        if (wikipediaContext) {
            const context = wikipediaContext
            wikipediaContext = null
            context.downloadsAvailable = downloadsAvailable
            layers.push(wikiPageComponent, context)
        } else {
            const context = travelContext
            travelContext = null
            layers.push(guidePage, {returnContext: context})
        }
    }
}

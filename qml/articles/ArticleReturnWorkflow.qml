import QtQuick

QtObject {
    id: workflow

    required property var layers
    required property Component guidePage
    required property Component articlePage
    required property Component wikiPageComponent
    property var travelContext: null
    property var wikipediaContext: null
    readonly property bool available: travelContext !== null || wikipediaContext !== null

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
            for (const entry of articles)
                workflow.layers.push(workflow.articlePage,
                    {article: entry.article, language: entry.language, guides: guides,
                     restoredScrollY: entry.scrollY ?? -1})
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

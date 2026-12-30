pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin
import "HelpCatalog.js" as Catalog

Kirigami.ScrollablePage {
    id: page
    objectName: "helpPage"
    required property HelpContent help
    signal closeRequested
    property var roots: []
    property var languages: []
    property var popular: []
    property var chats: []
    property var path: []
    property bool loading: false
    property string errorMessage: ""
    property string indexError: ""
    property string readerHtml: ""
    property string readerUrl: ""
    property string readerTitle: ""
    property var history: []
    property var catalogPosition: null
    property var pendingPosition: null
    property int positionGeneration: 0
    property var rotationPosition: null
    property int rotationRevision: 0
    Connections {
        objectName: "helpScrollPositionGuard"
        target: page.contentItem.QQC.ScrollBar.vertical
        function onPressedChanged() {
            if (target.pressed)
                page.invalidatePosition()
        }
    }
    property bool indexCached: false
    property bool articleCached: false
    property bool cached: readerUrl ? articleCached : indexCached
    property string pendingExternal: ""
    property var displayed: query.text.trim().length ? Catalog.search(roots, query.text)
        : (path.length ? path[path.length - 1].children : roots)
    title: readerUrl ? readerTitle : (path.length ? path[path.length - 1].title : qsTranslate("Main", "Help"))

    function load() {
        loading = true
        indexError = ""
        errorMessage = ""
        help.loadIndex()
    }
    function capturePassage() {
        const article = list.headerItem.reader
        const top = article.mapFromItem(list, 0, 0).y
        const position = article.positionAt(0, Math.max(0, top))
        const rect = article.positionToRectangle(position)
        const start = Math.max(0, position - 40)
        const end = Math.min(article.length, position + 40)
        return { position: position, offset: article.mapToItem(list, 0, rect.y).y,
                 context: article.getText(start, end), contextOffset: position - start,
                 original: article.getText(0, article.length) }
    }
    function captureResult(item, index) {
        const entry = displayed[index]
        if (!entry || entry.title !== item.title || entry.url !== item.url)
            return null
        const ancestry = Catalog.pathTo(roots, entry)
        if (!ancestry.length)
            return null
        const signature = JSON.stringify(ancestry.map(node => [node.title, node.url]))
        const delegate = index >= 0 ? list.itemAtIndex(index) : null
        return { signature: signature, offset: delegate ? delegate.mapToItem(list, 0, 0).y : 0 }
    }
    function invalidatePosition() {
        ++positionGeneration
        pendingPosition = null
        rotationPosition = null
    }
    function scheduleRotationRestore(saved) {
        const generation = positionGeneration
        const revision = ++rotationRevision
        Qt.callLater(() => {
            if (generation !== positionGeneration || pendingPosition !== saved || revision !== rotationRevision)
                return
            restorePassage()
            Qt.callLater(() => {
                if (generation === positionGeneration && pendingPosition === saved && revision === rotationRevision) {
                    pendingPosition = null
                    rotationPosition = null
                }
            })
        })
    }
    function passagePosition(saved, text) {
        if (!saved)
            return -1
        let position = saved.position
        if (saved.original !== text) {
            if (!saved.context)
                return -1
            const found = text.indexOf(saved.context)
            if (found < 0 || text.indexOf(saved.context, found + 1) >= 0)
                return -1
            position = found + saved.contextOffset
        }
        return position
    }
    function restorePassage() {
        const saved = pendingPosition
        if (!saved || !readerUrl || list.dragging || list.flicking)
            return false
        const article = list.headerItem.reader
        const position = passagePosition(saved, article.getText(0, article.length))
        if (position < 0)
            return false
        const rect = article.positionToRectangle(position)
        const y = article.mapToItem(list.contentItem, 0, rect.y).y - saved.offset
        list.contentY = Math.max(list.originY - list.topMargin,
                                 Math.min(y, list.originY + list.contentHeight - list.height + list.bottomMargin))
        return true
    }
    function restoreResult(saved) {
        const matches = []
        for (let i = 0; i < displayed.length; ++i) {
            const ancestry = Catalog.pathTo(roots, displayed[i])
            if (JSON.stringify(ancestry.map(node => [node.title, node.url])) === saved.signature)
                matches.push(i)
        }
        if (matches.length !== 1)
            return
        list.positionViewAtIndex(matches[0], ListView.Beginning)
        list.forceLayout()
        const delegate = list.itemAtIndex(matches[0])
        if (delegate)
            list.contentY = Math.max(list.originY, Math.min(
                list.contentY + delegate.mapToItem(list, 0, 0).y - saved.offset,
                list.originY + list.contentHeight - list.height + list.bottomMargin))
    }
    function readArticle(url, title, addHistory) {
        readArticleWithPosition(url, title, addHistory, null)
    }
    function readArticleWithPosition(url, title, addHistory, restore) {
        help.cancel()
        if (addHistory && readerUrl)
            history = history.concat([{ url: readerUrl, title: readerTitle, passage: capturePassage() }])
        invalidatePosition()
        pendingPosition = restore || null
        const sameArticle = readerUrl === url
        readerUrl = url
        readerTitle = title
        if (!sameArticle) {
            readerHtml = ""
            articleCached = false
        }
        errorMessage = ""
        loading = true
        help.loadArticle(url)
    }
    function back() {
        if (readerUrl) {
            if (history.length) {
                const item = history[history.length - 1]
                history = history.slice(0, -1)
                readArticleWithPosition(item.url, item.title, false, item.passage)
            } else {
                help.cancel()
                loading = false
                readerUrl = ""
                errorMessage = indexError
                const saved = catalogPosition
                invalidatePosition()
                const generation = positionGeneration
                if (saved)
                    Qt.callLater(() => { if (generation === positionGeneration) restoreResult(saved) })
            }
        } else if (query.text.length)
            query.text = ""
        else if (path.length)
            path = path.slice(0, -1)
        else
            closeRequested()
    }
    function openItem(item, index) {
        if (item.children.length) {
            const ancestry = Catalog.pathTo(roots, item)
            query.text = ""
            path = ancestry.length ? ancestry : path.concat([item])
        } else {
            const url = item.url.startsWith("/docs/user/")
                ? Catalog.articleUrl(item.url, languages, Qt.locale().name)
                : (item.url && help.linkKind("https://osmand.net/", item.url) === "article" ? item.url : "")
            if (url)
                catalogPosition = captureResult(item, index)
            if (url)
                readArticle(url, item.title, false)
            else
                errorMessage = qsTr("This topic has no article.")
        }
    }
    function external(url) {
        if (help.linkKind("https://osmand.net/", url) === "blocked") {
            errorMessage = qsTr("This link cannot be opened.")
            return
        }
        pendingExternal = url
        externalDialog.open()
    }
    function follow(link) {
        const kind = help.linkKind(readerUrl, link)
        const target = help.resolveLink(readerUrl, link).toString()
        const base = target.split("#")[0]
        if (kind === "article" && base === readerUrl.split("#")[0] && target.includes("#")) {
            history = history.concat([{ url: readerUrl, title: readerTitle, passage: capturePassage() }])
            invalidatePosition()
            readerUrl = target
            scrollToAnchor()
        } else if (kind === "article")
            readArticle(target, target, true)
        else if (kind === "external")
            external(target)
        else
            errorMessage = qsTr("This link cannot be opened.")
    }
    function scrollToAnchor() {
        const parts = readerUrl.split("#")
        if (parts.length < 2)
            return
        let anchor = parts.slice(1).join("#")
        try { anchor = decodeURIComponent(anchor) } catch (e) {}
        const position = help.anchorPosition(readerHtml, anchor)
        if (position >= 0) {
            const article = list.headerItem.reader
            const y = article.mapToItem(list.contentItem, 0, article.positionToRectangle(position).y).y
            list.contentY = Math.max(list.originY, Math.min(y, list.originY + list.contentHeight - list.height))
        } else
            errorMessage = qsTr("This section is unavailable.")
    }
    Component.onCompleted: load()
    Component.onDestruction: help.cancel()

    Connections {
        target: page.help
        function onIndexReady(json, cached, error) {
            if (page.readerUrl.length)
                return
            if (json.length) {
                try {
                    const data = JSON.parse(json)
                    page.roots = Catalog.parse(data)
                    page.languages = Array.isArray(data.languages) ? data.languages : []
                    page.popular = Catalog.group(data.android?.popularArticles, 5)
                    page.chats = Catalog.group(data.android?.telegramChats, 100)
                    page.indexCached = cached
                } catch (e) {
                    page.errorMessage = qsTr("The help topics could not be read.")
                }
            }
            if (error.length)
                page.errorMessage = error
            page.indexError = page.errorMessage
            if (!cached)
                page.loading = false
        }
        function onArticleReady(url, html, cached, error) {
            if (!page.readerUrl.length)
                return
            if (html.length) {
                const refreshing = !cached && page.readerHtml.length
                    && url.toString().split("#")[0] === page.readerUrl.split("#")[0]
                const current = refreshing ? (page.pendingPosition || page.capturePassage()) : null
                // Keep the displayed article if its current passage cannot be identified
                // unambiguously in the refreshed document. The cache may still update.
                if (current && page.passagePosition(current, page.help.plainArticleText(html)) < 0) {
                    page.pendingPosition = current
                    page.loading = false
                    const generation = page.positionGeneration
                    Qt.callLater(() => {
                        if (generation === page.positionGeneration && page.pendingPosition) {
                            page.restorePassage()
                            page.pendingPosition = null
                        }
                    })
                    return
                }
                page.readerHtml = html
                page.articleCached = cached
                const generation = page.positionGeneration
                Qt.callLater(() => {
                    if (generation !== page.positionGeneration)
                        return
                    if (page.pendingPosition)
                        page.restorePassage()
                    else if (current) {
                        page.pendingPosition = current
                        page.restorePassage()
                        page.pendingPosition = null
                    }
                    else
                        page.scrollToAnchor()
                })
            }
            if (error.length)
                page.errorMessage = error
            if (!cached)
                page.loading = false
        }
    }
    actions: [
        Kirigami.Action {
            objectName: "helpBack"
            text: qsTranslate("Main", "Back")
            icon.name: "go-previous"
            onTriggered: page.back()
        },
        Kirigami.Action {
            objectName: "helpRefresh"
            text: qsTr("Reload")
            icon.name: "view-refresh"
            enabled: !page.loading
            onTriggered: page.readerUrl ? page.readArticle(page.readerUrl, page.readerTitle, false) : page.load()
        }
    ]
    header: Kirigami.SearchField {
        id: query
        objectName: "helpSearch"
        visible: !page.readerUrl
        placeholderText: qsTr("Search help topics")
    }
    QQC.Dialog {
        id: externalDialog
        objectName: "helpExternalDialog"
        title: qsTr("Open external link?")
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.No
        modal: true
        anchors.centerIn: parent
        width: Math.max(0, Math.min(page.width - 2 * Kirigami.Units.largeSpacing, 400))
        contentItem: QQC.Label {
            objectName: "helpExternalUrl"
            text: page.pendingExternal
            wrapMode: Text.WrapAnywhere
        }
        onAccepted: {
            if (!Qt.openUrlExternally(page.pendingExternal))
                page.errorMessage = qsTr("Could not open the link.")
        }
    }
    ListView {
        id: list
        onMovementStarted: page.invalidatePosition()
        onWidthChanged: {
            if (page.readerUrl && page.readerHtml.length && !page.pendingPosition
                    && !dragging && !flicking) {
                page.pendingPosition = page.capturePassage()
                page.rotationPosition = page.pendingPosition
            }
            if (page.pendingPosition && page.pendingPosition === page.rotationPosition)
                page.scheduleRotationRestore(page.rotationPosition)
        }
        onContentHeightChanged: {
            const generation = page.positionGeneration
            if (page.pendingPosition && page.pendingPosition === page.rotationPosition)
                page.scheduleRotationRestore(page.rotationPosition)
            else if (page.pendingPosition)
                Qt.callLater(() => {
                    if (generation === page.positionGeneration && page.pendingPosition)
                        page.restorePassage()
                })
        }
        model: page.readerUrl ? [] : page.displayed
        header: ColumnLayout {
            readonly property alias reader: article
            width: list.width
            QQC.BusyIndicator { Layout.alignment: Qt.AlignHCenter; running: page.loading; visible: running }
            QQC.Label {
                objectName: "helpError"
                Layout.fillWidth: true
                visible: page.errorMessage.length > 0
                text: page.errorMessage
                wrapMode: Text.Wrap
            }
            QQC.Button {
                objectName: "helpRetry"
                visible: page.errorMessage.length > 0
                enabled: !page.loading
                text: qsTr("Retry")
                onClicked: page.readerUrl ? page.readArticle(page.readerUrl, page.readerTitle, false) : page.load()
            }
            QQC.Label {
                visible: page.cached
                text: qsTr("Showing cached help")
            }
            TextEdit {
                id: article
                objectName: "helpArticle"
                Layout.fillWidth: true
                visible: page.readerUrl.length > 0
                textFormat: Text.RichText
                text: page.readerHtml
                wrapMode: Text.Wrap
                readOnly: true
                selectByMouse: true
                color: Kirigami.Theme.textColor
                onLinkActivated: link => page.follow(link)
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: !page.readerUrl && !page.loading && page.roots.length > 0 && page.displayed.length === 0
                text: qsTr("No matching help topics")
            }
            Kirigami.Heading {
                visible: !page.readerUrl && !page.path.length && !query.text.length && page.popular.length > 0
                text: qsTr("Most viewed")
                level: 2
            }
            Repeater {
                model: !page.readerUrl && !page.path.length && !query.text.length ? page.popular : []
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    Layout.fillWidth: true
                    text: modelData.title
                    onClicked: page.openItem(modelData)
                }
            }
            Kirigami.Heading {
                visible: !page.readerUrl && !page.path.length && !query.text.length && page.roots.length > 0
                text: qsTr("User guide")
                level: 2
            }
        }
        delegate: QQC.ItemDelegate {
            required property var modelData
            required property int index
            objectName: "helpTopic" + index
            width: list.width
            text: modelData.title + (modelData.children.length ? " ›" : "")
            onClicked: page.openItem(modelData, index)
        }
        footer: HelpCatalogFooter {
            width: list.width
            visible: !page.readerUrl && !page.path.length && !query.text.length
            height: visible ? implicitHeight : 0
            chats: page.chats
            onSupportRequested: {
                if (!Qt.openUrlExternally(page.help.supportEmail()))
                    page.errorMessage = qsTr("Could not open your email application.")
            }
            onExternalRequested: url => page.external(url)
            onArticleRequested: (url, title) => page.readArticle(url, title, false)
        }
    }
}

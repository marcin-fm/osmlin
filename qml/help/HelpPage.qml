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
    property string readerHtml: ""
    property string readerUrl: ""
    property string readerTitle: ""
    property var history: []
    property bool indexCached: false
    property bool articleCached: false
    property bool cached: readerUrl ? articleCached : indexCached
    property string pendingExternal: ""
    property var displayed: query.text.trim().length ? Catalog.search(roots, query.text)
        : (path.length ? path[path.length - 1].children : roots)
    title: readerUrl ? readerTitle : (path.length ? path[path.length - 1].title : qsTr("Help"))

    function load() {
        loading = true
        errorMessage = ""
        help.loadIndex()
    }
    function readArticle(url, title, addHistory) {
        help.cancel()
        if (addHistory && readerUrl)
            history = history.concat([{ url: readerUrl, title: readerTitle }])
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
                readArticle(item.url, item.title, false)
            } else {
                help.cancel()
                loading = false
                readerUrl = ""
                errorMessage = ""
            }
        } else if (query.text.length)
            query.text = ""
        else if (path.length)
            path = path.slice(0, -1)
        else
            closeRequested()
    }
    function openItem(item) {
        if (item.children.length) {
            const ancestry = Catalog.pathTo(roots, item)
            query.text = ""
            path = ancestry.length ? ancestry : path.concat([item])
        } else {
            const url = item.url.startsWith("/docs/user/")
                ? Catalog.articleUrl(item.url, languages, Qt.locale().name)
                : (item.url && help.linkKind("https://osmand.net/", item.url) === "article" ? item.url : "")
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
            history = history.concat([{ url: readerUrl, title: readerTitle }])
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
        if (position >= 0)
            list.contentY = Math.max(0, article.y + article.positionToRectangle(position).y)
        else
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
            if (!cached)
                page.loading = false
        }
        function onArticleReady(url, html, cached, error) {
            if (!page.readerUrl.length)
                return
            if (html.length) {
                page.readerHtml = html
                page.articleCached = cached
                Qt.callLater(page.scrollToAnchor)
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
            text: qsTr("Back")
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
        title: qsTr("Open external link?")
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.No
        modal: true
        anchors.centerIn: parent
        QQC.Label { text: page.pendingExternal; wrapMode: Text.WrapAnywhere; width: Math.min(page.width - 80, 400) }
        onAccepted: {
            if (!Qt.openUrlExternally(page.pendingExternal))
                page.errorMessage = qsTr("Could not open the link.")
        }
    }
    ListView {
        id: list
        model: page.readerUrl ? [] : page.displayed
        header: ColumnLayout {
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
            onClicked: page.openItem(modelData)
        }
        footer: ColumnLayout {
            width: list.width
            visible: !page.readerUrl && !page.path.length && !query.text.length
            Kirigami.Heading { text: qsTr("Contact us"); level: 2 }
            QQC.ItemDelegate { Layout.fillWidth: true; text: qsTr("Contact support"); onClicked: {
                if (!Qt.openUrlExternally(page.help.supportEmail()))
                    page.errorMessage = qsTr("Could not open your email application.")
            } }
            QQC.ItemDelegate { Layout.fillWidth: true; text: qsTr("GitHub discussions"); onClicked: page.external("https://github.com/osmandapp/OsmAnd/discussions") }
            Repeater {
                model: page.chats
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    Layout.fillWidth: true
                    text: modelData.title
                    onClicked: page.external(modelData.url)
                }
            }
            QQC.ItemDelegate { Layout.fillWidth: true; text: "X"; onClicked: page.external("https://x.com/osmandapp") }
            QQC.ItemDelegate { Layout.fillWidth: true; text: "Reddit"; onClicked: page.external("https://www.reddit.com/r/OsmAnd") }
            QQC.ItemDelegate { Layout.fillWidth: true; text: "Facebook"; onClicked: page.external("https://www.facebook.com/osmandapp") }
            Kirigami.Heading { text: qsTr("Report an issue"); level: 2 }
            QQC.ItemDelegate { Layout.fillWidth: true; text: qsTr("Open issue on GitHub"); onClicked: page.external("https://github.com/osmandapp/OsmAnd/issues") }
            Kirigami.Heading { text: qsTr("About OsmAnd"); level: 2 }
            QQC.ItemDelegate { Layout.fillWidth: true; text: qsTr("About OsmAnd"); onClicked: page.readArticle("https://docs.osmand.net/help-online/about", text, false) }
            QQC.ItemDelegate { Layout.fillWidth: true; text: qsTr("What's new"); onClicked: page.readArticle("https://docs.osmand.net/docs/versions/future-android", text, false) }
            QQC.ItemDelegate { Layout.fillWidth: true; text: qsTr("Free versions"); onClicked: page.readArticle("https://docs.osmand.net/docs/versions/free-versions", text, false) }
        }
    }
}

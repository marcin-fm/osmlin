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
    property real restoredScrollY: -1
    readonly property var translation: article.translations[language]
    readonly property var sections: translation.sections || []
    readonly property int firstHeading: sections.length && !sections[0].heading ? 1 : 0
    readonly property bool saved: guide.saved.some(entry => entry.id === article.id)
    property string resolvingLink: ""
    property string loadingTrackLanguage: ""
    property var pendingGeoTarget: null
    signal closeRequested
    signal mapRequested(point location, string title, string detail)
    signal parentRequested(string title)
    signal linkedArticleRequested(var article)
    signal linkedLocationRequested(var target)
    signal linkedWikipediaRequested(point location, string title, string reference)
    signal linkedTrackRequested(string title)
    signal linkedWaypointRequested(var target, string title)
    signal wikipediaDownloadRequested(point location, string title)
    signal mapDownloadRequested(point location, string title)

    title: translation.title
    Component.onCompleted: {
        if (restoredScrollY >= 0)
            Qt.callLater(() => page.flickable.contentY = restoredScrollY)
    }
    actions: [
        Kirigami.Action {
            objectName: "closeTravelArticle"
            text: qsTr("Back to travel guides")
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
            if (article.id !== undefined) {
                if (article.id !== page.article.id)
                    page.linkedArticleRequested(article)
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
            model: page.translation.images || []
            delegate: ColumnLayout {
                required property var modelData
                property url resolvedSource: ""
                function refreshImage() { resolvedSource = page.guide.cachedArticleImage(modelData.source || "") }
                Component.onCompleted: refreshImage()
                Connections {
                    target: page.guide
                    function onArticleImageChanged(source) {
                        if (source === modelData.source)
                            refreshImage()
                    }
                    function onImageDownloadPolicyChanged() { refreshImage() }
                }
                Layout.fillWidth: true
                Image {
                    id: travelImage
                    objectName: "travelArticleImage"
                    Layout.fillWidth: true
                    Layout.preferredHeight: status === Image.Ready ? Math.min(300, implicitHeight) : 0
                    source: parent.resolvedSource
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    Accessible.name: modelData.alt || qsTr("Article image")
                }
                QQC.Label {
                    objectName: "travelImageUnavailable"
                    visible: parent.resolvedSource.toString().length === 0 || travelImage.status === Image.Error
                    text: modelData.alt ? qsTr("Image unavailable: %1").arg(modelData.alt) : qsTr("Image unavailable")
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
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
    Kirigami.Dialog {
        id: contents
        objectName: "travelArticleOutline"
        title: qsTr("Contents")
        standardButtons: Kirigami.Dialog.Close
        ColumnLayout {
            Repeater {
                model: page.sections.slice(page.firstHeading)
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    required property int index
                    objectName: "travelArticleHeading" + index
                    Layout.fillWidth: true
                    Layout.leftMargin: Math.max(0, modelData.level - 2) * Kirigami.Units.smallSpacing
                    text: modelData.heading
                    onClicked: {
                        const scroll = page.flickable
                        const section = sectionItems.itemAt(index + page.firstHeading)
                        const y = section.mapToItem(scroll.contentItem, 0, 0).y
                        scroll.contentY = Math.max(scroll.originY, Math.min(y,
                            scroll.originY + scroll.contentHeight - scroll.height))
                        contents.close()
                    }
                }
            }
        }
    }
}

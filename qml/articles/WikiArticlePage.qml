pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "wikiArticlePage"

    required property string placeName
    required property bool downloadsAvailable
    required property point location
    required property TravelGuide guide
    property bool loading: true
    property var translations: ({})
    property string language
    property var history: []
    readonly property var article: translations[language]
    readonly property var sections: article?.sections || []
    readonly property int firstHeading: sections.length && !sections[0].heading ? 1 : 0
    signal closeRequested
    signal downloadRequested
    signal linkedArticleRequested(string title, string reference)
    signal linkLookupCancelled
    signal linkedLocationRequested(var target)

    title: article?.title || placeName
    actions: Kirigami.Action {
        objectName: "closeWikiArticle"
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: {
            if (page.history.length) {
                page.linkLookupCancelled()
                const previous = page.history[page.history.length - 1]
                page.history = page.history.slice(0, -1)
                page.restoreArticleState(previous)
            } else {
                page.closeRequested()
            }
        }
    }

    function currentArticleState() {
        return {translations, language, placeName, scrollY: flickable.contentY}
    }

    function restoreArticleState(previous) {
        showArticle(previous.language, previous.translations)
        placeName = previous.placeName
        Qt.callLater(function() {
            page.flickable.contentY = Math.max(page.flickable.originY,
                Math.min(previous.scrollY, page.flickable.originY
                         + Math.max(0, page.flickable.contentHeight - page.flickable.height)))
        })
    }

    function showArticle(selectedLanguage: string, localTranslations: var) {
        translations = localTranslations
        language = selectedLanguage
        loading = false
    }

    QQC.Dialog {
        id: externalLink
        objectName: "wikiExternalLink"
        property url targetUrl
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width, Kirigami.Units.gridUnit * 24)
        modal: true
        title: qsTr("Open in browser?")
        standardButtons: QQC.Dialog.Open | QQC.Dialog.Cancel
        onAccepted: Qt.openUrlExternally(targetUrl)
        contentItem: QQC.Label {
            text: externalLink.targetUrl.toString()
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
        }
    }

    ColumnLayout {
        QQC.BusyIndicator {
            objectName: "wikiArticleLoading"
            Layout.alignment: Qt.AlignHCenter
            Accessible.name: qsTr("Looking for an offline Wikipedia article")
            visible: page.loading
            running: visible
        }

        Kirigami.PlaceholderMessage {
            objectName: "wikiArticleUnavailable"
            Layout.alignment: Qt.AlignHCenter
            Layout.fillWidth: true
            visible: !page.loading && !page.article
            text: qsTr("No offline article found")
            explanation: qsTr("Download the Wikipedia map for this region to read articles offline.")
            helpfulAction: Kirigami.Action {
                objectName: "downloadWikipediaMap"
                text: qsTr("Offline maps")
                enabled: page.downloadsAvailable
                onTriggered: page.downloadRequested()
            }
        }

        QQC.ComboBox {
            objectName: "wikiArticleLanguage"
            Layout.fillWidth: true
            visible: model.length > 1
            Accessible.name: qsTr("Article language")
            model: Object.keys(page.translations).sort()
            currentIndex: model.indexOf(page.language)
            onActivated: {
                page.language = currentText
                page.flickable.contentY = page.flickable.originY
            }
        }

        QQC.Label {
            objectName: "wikiArticleMediaUnavailable"
            Layout.fillWidth: true
            visible: (page.article?.imageCount || 0) > (page.article?.images || []).length
            text: qsTr("Some article images are not available offline.")
            wrapMode: Text.Wrap
        }
        QQC.ComboBox {
            objectName: "wikiImagePolicy"
            Layout.fillWidth: true
            visible: page.guide !== null
            Accessible.name: qsTr("Article image downloads")
            model: [qsTr("Images off"), qsTr("Images on"), qsTr("Images on Wi-Fi")]
            currentIndex: page.guide?.imageDownloadPolicy ?? 0
            onActivated: page.guide.imageDownloadPolicy = currentIndex
        }
        Repeater {
            model: page.article?.images || []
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
                    id: wikiImage
                    objectName: "wikiArticleImage"
                    Layout.fillWidth: true
                    Layout.preferredHeight: status === Image.Ready ? Math.min(300, implicitHeight) : 0
                    source: parent.resolvedSource
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    Accessible.name: modelData.alt || qsTr("Article image")
                }
                QQC.Label {
                    objectName: "wikiImageUnavailable"
                    visible: parent.resolvedSource.toString().length === 0 || wikiImage.status === Image.Error
                    text: modelData.alt ? qsTr("Image unavailable: %1").arg(modelData.alt) : qsTr("Image unavailable")
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
        QQC.Label {
            objectName: "wikiArticleBody"
            Layout.fillWidth: true
            visible: !!page.article && !page.sections.length
            text: page.article?.body || ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        QQC.Button {
            objectName: "wikiArticleContents"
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
                required property int index
                required property var modelData
                Layout.fillWidth: true
                Kirigami.Heading {
                    objectName: "wikiArticleSectionHeading" + sectionView.index
                    Layout.fillWidth: true
                    Accessible.role: Accessible.Heading
                    visible: text.length > 0
                    text: sectionView.modelData.heading
                    level: Math.max(1, Math.min(5, sectionView.modelData.level))
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    objectName: "wikiArticleSectionBody"
                    Layout.fillWidth: true
                    text: sectionView.modelData.body
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }
        Repeater {
            model: page.article?.links || []
            delegate: QQC.Button {
                required property var modelData
                required property int index
                objectName: "wikiArticleLink" + index
                Layout.fillWidth: true
                enabled: !page.loading
                text: modelData.text
                onClicked: {
                    if (modelData.url.startsWith("geo:")) {
                        const target = page.guide.linkTarget(modelData.url)
                        if (target.location !== undefined)
                            page.linkedLocationRequested(target)
                        return
                    }
                    const match = /^https?:\/\/([a-z0-9-]+)(?:\.m)?\.wikipedia\.org\/wiki\/([^?#]+)/i.exec(modelData.url)
                    if (match) {
                        let title
                        try { title = decodeURIComponent(match[2]).replace(/_/g, " ") }
                        catch (e) { return }
                        page.history = page.history.concat([page.currentArticleState()])
                        page.placeName = title
                        page.translations = ({})
                        page.loading = true
                        page.linkedArticleRequested(title, modelData.url)
                    } else {
                        externalLink.targetUrl = modelData.url
                        externalLink.open()
                    }
                }
            }
        }
    }
    Kirigami.Dialog {
        id: contents
        objectName: "wikiArticleOutline"
        title: qsTr("Contents")
        standardButtons: Kirigami.Dialog.Close
        ColumnLayout {
            Repeater {
                model: page.sections.slice(page.firstHeading)
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    required property int index
                    objectName: "wikiArticleHeading" + index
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

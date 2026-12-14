pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: footer
    required property var chats
    signal supportRequested()
    signal externalRequested(string url)
    signal articleRequested(string url, string title)
    Kirigami.Heading { text: qsTranslate("HelpPage", "Contact us"); level: 2 }
    QQC.ItemDelegate { Layout.fillWidth: true; text: qsTranslate("HelpPage", "Contact support"); onClicked: footer.supportRequested() }
    QQC.ItemDelegate { Layout.fillWidth: true; text: qsTranslate("HelpPage", "GitHub discussions"); onClicked: footer.externalRequested("https://github.com/osmandapp/OsmAnd/discussions") }
    Repeater {
        model: footer.chats
        delegate: QQC.ItemDelegate {
            required property var modelData
            Layout.fillWidth: true
            text: modelData.title
            onClicked: footer.externalRequested(modelData.url)
        }
    }
    QQC.ItemDelegate { Layout.fillWidth: true; text: "X"; onClicked: footer.externalRequested("https://x.com/osmandapp") }
    QQC.ItemDelegate { Layout.fillWidth: true; text: "Reddit"; onClicked: footer.externalRequested("https://www.reddit.com/r/OsmAnd") }
    QQC.ItemDelegate { Layout.fillWidth: true; text: "Facebook"; onClicked: footer.externalRequested("https://www.facebook.com/osmandapp") }
    Kirigami.Heading { text: qsTranslate("HelpPage", "Report an issue"); level: 2 }
    QQC.ItemDelegate { objectName: "helpReportIssue"; Layout.fillWidth: true; text: qsTranslate("HelpPage", "Open issue on GitHub"); onClicked: footer.externalRequested("https://github.com/osmandapp/OsmAnd/issues") }
    Kirigami.Heading { text: qsTranslate("HelpPage", "About OsmAnd"); level: 2 }
    QQC.ItemDelegate { Layout.fillWidth: true; text: qsTranslate("HelpPage", "About OsmAnd"); onClicked: footer.articleRequested("https://docs.osmand.net/help-online/about", text) }
    QQC.ItemDelegate { Layout.fillWidth: true; text: qsTranslate("HelpPage", "What's new"); onClicked: footer.articleRequested("https://docs.osmand.net/docs/versions/future-android", text) }
    QQC.ItemDelegate { Layout.fillWidth: true; text: qsTranslate("HelpPage", "Free versions"); onClicked: footer.articleRequested("https://docs.osmand.net/docs/versions/free-versions", text) }
}

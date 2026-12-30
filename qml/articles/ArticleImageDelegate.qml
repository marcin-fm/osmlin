pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import Osmlin

ColumnLayout {
    id: imageDelegate

    required property TravelGuide guide
    required property var imageData
    required property string imageObjectName
    required property string unavailableObjectName
    required property string genericImageName
    required property string unavailableImageText
    property url resolvedSource: ""
    property int loadingRevision: 0
    readonly property bool loading: (loadingRevision, guide.articleImageLoading(imageData.source || ""))
                                    || articleImage.status === Image.Loading
    signal loadingMayHaveChanged()

    function refreshImage() {
        resolvedSource = guide.cachedArticleImage(imageData.source || "")
        ++loadingRevision
        loadingMayHaveChanged()
    }
    Component.onCompleted: refreshImage()

    Connections {
        target: imageDelegate.guide
        function onArticleImageChanged(source) {
            if (source === imageDelegate.imageData.source)
                imageDelegate.refreshImage()
        }
        function onImageDownloadPolicyChanged() { imageDelegate.refreshImage() }
    }

    Layout.fillWidth: true
    Image {
        id: articleImage
        objectName: imageDelegate.imageObjectName
        Layout.fillWidth: true
        Layout.preferredHeight: status === Image.Ready ? Math.min(300, implicitHeight) : 0
        source: imageDelegate.resolvedSource
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        onStatusChanged: imageDelegate.loadingMayHaveChanged()
        Accessible.name: imageDelegate.imageData.alt || imageDelegate.genericImageName
    }
    QQC.Label {
        objectName: imageDelegate.unavailableObjectName
        visible: imageDelegate.resolvedSource.toString().length === 0 || articleImage.status === Image.Error
        text: imageDelegate.unavailableImageText
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
}

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog
    objectName: "quickAddressDialog"

    required property var search
    property int serial: 0
    property var pending: null
    signal completed(var pending, string name, bool forceEditor)

    function lookup(action, options, location) {
        pending = { action: action, options: options, location: location, id: ++serial }
        open()
        search.lookupQuickActionAddress(location, serial)
    }

    function finish(name, forceEditor) {
        const request = pending
        if (!request)
            return
        pending = null
        close()
        completed(request, name, forceEditor)
    }

    Connections {
        target: dialog.search
        function onQuickActionAddressReady(requestId, address) {
            if (dialog.pending && dialog.pending.id === requestId)
                dialog.finish(address, !address)
        }
    }

    parent: QQC.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 25)
    modal: true
    closePolicy: QQC.Popup.NoAutoClose
    title: qsTranslate("Main", "Search address")
    contentItem: QQC.Label { text: qsTranslate("Main", "Looking up the address…") }
    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "quickAddressSkip"
            text: qsTranslate("Main", "Skip")
            onClicked: dialog.finish(dialog.pending?.action === "add.favorite"
                                     ? qsTranslate("Main", "Favorite") : qsTranslate("Main", "Waypoint"), false)
        }
        QQC.Button {
            objectName: "quickAddressEnterName"
            text: qsTranslate("Main", "Enter name")
            onClicked: dialog.finish("", true)
        }
    }
}

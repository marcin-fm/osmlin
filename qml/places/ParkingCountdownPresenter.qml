import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts

QQC.Label {
    id: parkingCountdownPresenter
    objectName: "parkingCountdownPresenter"
    Layout.fillWidth: true
    visible: text.length > 0
    wrapMode: Text.Wrap
    required property var pickup
    required property double now
    property bool parked: false
    property string fallbackText: ""

    readonly property bool hasPickupTime: pickup instanceof Date && !isNaN(pickup.getTime())
    readonly property string countdownText: {
        if (!hasPickupTime)
            return qsTranslate("Main", "No time limit")

        const difference = pickup.getTime() - now
        const minutes = Math.ceil(Math.abs(difference) / 60000)
        const status = difference < 0
            ? qsTranslate("Main", "%1 min overdue").arg(minutes)
            : qsTranslate("Main", "%1 min left").arg(minutes)
        return qsTranslate("Main", "Pick up by %1 · %2")
            .arg(Qt.formatDateTime(pickup, Locale.ShortFormat)).arg(status)
    }
    text: parked ? countdownText : fallbackText
}

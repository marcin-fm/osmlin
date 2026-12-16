pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC

QQC.ComboBox {
    required property var profileOptions

    model: profileOptions
    textRole: "label"
    valueRole: "id"
}

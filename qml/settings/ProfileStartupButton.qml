pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import Osmlin

QQC.Button {
    id: button
    required property ApplicationProfiles profiles
    required property string lastUsedText
    required property string accessibleFormat

    text: !profiles ? "" : profiles.rememberLast ? lastUsedText
        : (profiles.profiles.find(profile => profile.id === profiles.startup)?.label ?? "")
    Accessible.name: accessibleFormat.arg(text)
    contentItem: QQC.Label {
        text: button.text
        wrapMode: Text.Wrap
        color: button.palette.buttonText
        verticalAlignment: Text.AlignVCenter
    }
}

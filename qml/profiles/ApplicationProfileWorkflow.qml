import QtQuick

QtObject {
    id: workflow

    required property var profiles
    required property var routePlanner

    function cycle(delta) {
        if (!profiles)
            return
        const available = profiles.profiles.filter(profile => profile.available)
        const index = available.findIndex(profile => profile.id === profiles.active)
        if (index >= 0 && available.length > 1)
            profiles.active = available[(index + delta + available.length) % available.length].id
    }

    function applyActiveProfile() {
        routePlanner.autoFollowProfile = profiles?.active ?? ""
        // This setter can synchronously publish a route profile change.
        // Read live state afterwards so a nested active-profile change wins.
        const active = profiles?.active ?? ""
        if (!routePlanner.guiding && !routePlanner.guidancePaused && active !== "default")
            routePlanner.selectedApplicationProfile = active
    }

    property Connections activeProfileConnection: Connections {
        target: workflow.profiles
        function onActiveChanged() { workflow.applyActiveProfile() }
    }
}

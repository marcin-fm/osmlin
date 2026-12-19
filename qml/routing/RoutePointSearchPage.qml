pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import Osmlin

SearchPage {
    id: page
    objectName: "routePointSearchPage"

    required property var planner
    property bool selectingStop: true
    property bool selectingStart: false
    selectingRoutePoint: true
    title: selectingStop ? qsTranslate("Main", "Add stop")
        : selectingStart ? qsTranslate("Main", "Change start") : qsTranslate("Main", "Change destination")

    onPlaceChosen: (location, title, detail, wikipedia, osmPoi, historical, address, favorite, historyPoi, coordinateResult, navigationAddress) => {
        const name = coordinateResult ? "" : (navigationAddress || title)
        const accepted = page.selectingStop ? page.planner.insertStop(location, 1, name, !!navigationAddress)
            : page.planner.replaceDraftEndpoint(location, page.selectingStart, name, !!navigationAddress)
        if (accepted)
            page.closeRequested()
        else
            stopInsertError.open()
    }

    QQC.Dialog {
        id: stopInsertError
        title: page.selectingStop ? qsTranslate("Main", "Cannot add stop") : qsTranslate("Main", "Cannot change endpoint")
        standardButtons: QQC.Dialog.Ok
        QQC.Label {
            text: qsTranslate("Main", "Choose a different location or reopen route stops.")
            wrapMode: Text.Wrap
        }
    }
}

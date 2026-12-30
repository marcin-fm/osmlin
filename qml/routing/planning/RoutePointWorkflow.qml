pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import Osmlin

QtObject {
    id: workflow

    required property var pageStack
    required property RoutePlanner planner
    required property var search
    required property var profiles
    required property var history
    required property var navigationHistory
    required property point historyMapCenter
    required property var historyLocation
    required property bool compactLayout
    property var offlineMapsAction: null
    signal sortRequested()

    function openChooser(point: string, fromPlanner: bool) {
        pointChooser.pointType = point
        pointChooser.fromPlanner = fromPlanner
        pointChooser.open()
    }

    function openSearch(point: string, fromPlanner: bool, address: bool) {
        const properties = {
            selectingStop: point === "stop",
            selectingStart: point === "start"
        }
        workflow.search.query = ""
        workflow.search.browseAddresses(address ? MapSearch.Address : MapSearch.Everywhere)
        if (fromPlanner)
            workflow.pageStack.push(workflow.stopsPage, QQC.StackView.Immediate)
        workflow.pageStack.push(stopSearchPage, properties)
    }

    property Component stopsPage: Component {
        RouteStopsPage {
            planner: workflow.planner
            onCloseRequested: workflow.pageStack.pop()
            onPointRequested: point => workflow.openChooser(point, false)
            onSortRequested: workflow.sortRequested()
        }
    }

    property RoutePointChooser pointChooser: RoutePointChooser {
        onSearchRequested: address =>
            workflow.openSearch(pointType, fromPlanner, address)
    }

    property Component stopSearchPage: Component {
        RoutePointSearchPage {
            offlineMapsAction: workflow.offlineMapsAction
            planner: workflow.planner
            search: workflow.search
            compactLayout: workflow.compactLayout
            profiles: workflow.profiles
            history: workflow.history
            navigationHistory: workflow.navigationHistory
            historyMapCenter: workflow.historyMapCenter
            historyLocation: workflow.historyLocation
            onCloseRequested: workflow.pageStack.pop()
        }
    }
}

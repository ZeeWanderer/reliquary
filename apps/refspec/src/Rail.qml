pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

ScrollSurface {
    id: track
    anchors.fill: view
    readonly property bool scrolling: rail.pressed || view.moving || coasting
    property Component overview
    property alias mapping: rail.mapping
    readonly property bool fade: !!Window.window?.work?.prefs?.hideRails
    onOffsetChanged: if (fade) linger.restart()
    onTravelChanged: if (fade) linger.restart()
    Timer { id: linger; interval: 950 }
    HoverHandler { id: overView; parent: track; blocking: false; enabled: track.fade }
    readonly property real trackWidth: rail.width
    readonly property real rowWidth: Math.max(0,width-(travel>0 ? rail.width : 0))
    ScrollRail {
        id: rail
        surface: track
        handle: thumb
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
        readonly property int runnerWidth: 5
        width: track.overview ? 10+2*runnerWidth : well.implicitWidth
        inset: 2
        visible: track.travel>0
        opacity: !track.fade || pressed || containsMouse || overView.hovered || linger.running ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 130 } }
        clip: true
        ScrollWell { id: well; anchors.fill: parent }
        Loader {
            active: !!track.overview
            sourceComponent: track.overview
            anchors.fill: parent; anchors.margins: rail.inset
            anchors.leftMargin: rail.runnerWidth; anchors.rightMargin: rail.runnerWidth
        }
        Loader {
            id: thumb
            x: track.overview ? 0 : rail.inset
            width: rail.width-2*x
            readonly property real space: Math.max(0,rail.height-2*rail.inset)
            readonly property real fraction: rail.mapping ? rail.mapping.size :
                track.view.height/Math.max(1,track.travel+track.view.height)
            height: Math.min(space,Math.max(26,Math.round(space*fraction)))
            sourceComponent: track.overview ? carriage : cap
            Component {
                id: carriage
                MapGrip { runnerWidth: rail.runnerWidth; pressed: rail.pressed; hovered: rail.overGrip }
            }
            Component {
                id: cap
                ScrollGrip { pressed: rail.pressed; hovered: rail.overGrip }
            }
        }
    }
}

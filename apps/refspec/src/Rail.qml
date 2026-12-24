pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

ScrollSurface {
    id: track
    anchors.fill: view
    readonly property bool scrolling: rail.pressed || view.moving || coasting
    property Component overview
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
        width: well.implicitWidth+(track.overview ? 9 : 0)
        inset: 2
        visible: track.travel>0
        opacity: !track.fade || pressed || containsMouse || overView.hovered || linger.running ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 130 } }
        clip: true
        // Keep the change map visible beside the moving cap, even when
        // the visible portion occupies almost the entire file.
        Rectangle {
            id: overviewStrip
            visible: !!track.overview
            width: rail.width-well.width; height: rail.height
            color: "#101418"
            Loader {
                anchors.fill: parent
                anchors { leftMargin: 1; topMargin: rail.inset; bottomMargin: rail.inset }
                active: !!track.overview
                sourceComponent: track.overview
            }
        }
        ScrollWell { id: well; x: overviewStrip.width; height: parent.height }
        ScrollGrip {
            id: thumb
            pressed: rail.pressed; hovered: rail.overGrip
            x: well.x+rail.inset; width: well.width-2*rail.inset
            readonly property real space: Math.max(0,rail.height-2*rail.inset)
            height: Math.min(space,Math.max(26,Math.round(space*track.view.height/(track.travel+track.view.height))))
            Rectangle {
                visible: !!track.overview
                x: -thumb.x; width: overviewStrip.width; height: thumb.height
                color: "#22ffffff"
                readonly property color tick: thumb.pressed ? "#ffc06c" : "#c8ced6"
                Rectangle { width: parent.width; height: 1; color: parent.tick }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: parent.tick }
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

ScrollSurface {
    id: area
    anchors.fill: view
    z: 1
    visible: view.visible
    enabled: visible && view.enabled
    property bool reordering: false
    blocked: reordering || rail.scrubbing
    onEnabledChanged: if (!enabled && view) interrupt()
    onReorderingChanged: if (reordering) interrupt()
    readonly property int gutter: travel > 0 ? 14 : 0
    function interrupt() {
        rail.cancelDrag();
        stop();
    }
    function resetPosition() {
        rail.cancelDrag();
        home();
    }
    // A key can land on the same row after the user scrolled it out of sight.
    function step(direction: int) {
        const list = view as ListView;
        interrupt();
        if (direction > 0) list.incrementCurrentIndex();
        else list.decrementCurrentIndex();
        if (list.currentIndex >= 0) list.positionViewAtIndex(list.currentIndex, ListView.Contain);
    }
    Connections {
        target: area.view instanceof ListView || area.view instanceof GridView ? area.view : null
        function onCurrentIndexChanged() { area.interrupt(); }
        function onCountChanged() { area.interrupt(); }
    }
    Connections {
        target: area.Window.window
        function onActiveChanged() { if (!area.Window.window?.active) area.interrupt(); }
    }
    ScrollRail {
        id: rail
        surface: area
        visible: area.travel > 0
        // MouseArea.enabled can stay true under a disabled parent.
        enabled: visible && area.enabled && !area.reordering
        opacity: enabled ? 1 : 0.45
        anchors.right: parent.right
        height: parent.height
        width: 12
        handle: grip
        Rectangle {
            id: grip
            width: 8
            x: 2
            height: Math.min(parent.height, Math.max(30, parent.height * area.view.visibleArea.heightRatio))
            radius: 4
            color: "#b4c0c6"
        }
    }
}

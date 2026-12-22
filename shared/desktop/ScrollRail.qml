pragma ComponentBehavior: Bound
import QtQuick

MouseArea {
    id: rail
    required property ScrollSurface surface
    required property Item handle
    property real inset: 0
    readonly property real run: Math.max(0, height - handle.height - 2 * inset)
    readonly property bool overGrip: containsMouse && mouseY >= handle.y && mouseY <= handle.y + handle.height
    property real grab: 0
    objectName: "scrollRail"
    enabled: surface.travel > 0
    hoverEnabled: true
    preventStealing: true
    cursorShape: pressed ? Qt.ClosedHandCursor : overGrip ? Qt.OpenHandCursor : Qt.PointingHandCursor
    Binding {
        target: rail.handle
        property: "y"
        value: rail.inset + rail.run * Math.min(1, Math.max(0, rail.surface.offset / Math.max(1, rail.surface.travel)))
    }
    function scrub(y: real) {
        if (run > 0) surface.seek((y - grab - inset) * surface.travel / run)
    }
    onPressed: mouse => {
        surface.stop()
        if (mouse.y >= handle.y && mouse.y <= handle.y + handle.height) {
            grab = mouse.y - handle.y
        } else {
            grab = handle.height / 2
            scrub(mouse.y)
        }
    }
    onPositionChanged: mouse => { if (pressed) scrub(mouse.y) }
    Accessible.role: Accessible.ScrollBar
    Accessible.name: "Scroll position"
    Accessible.onIncreaseAction: { surface.stop(); surface.seek(surface.offset + surface.view.height) }
    Accessible.onDecreaseAction: { surface.stop(); surface.seek(surface.offset - surface.view.height) }
}

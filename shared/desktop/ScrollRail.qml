pragma ComponentBehavior: Bound
import QtQuick

MouseArea {
    id: rail
    required property ScrollSurface surface
    required property Item handle
    // An indexed overview can have a stable coordinate system even when
    // the Flickable estimates its pixel extent from the current delegates.
    property QtObject mapping
    readonly property real gripPosition: mapping ? mapping.position : surface.offset / Math.max(1, surface.travel)
    property real dragPosition: -1
    property real inset: 0
    readonly property real run: Math.max(0, height - handle.height - 2 * inset)
    readonly property bool overGrip: containsMouse && mouseY >= handle.y && mouseY <= handle.y + handle.height
    property real grab: 0
    // A model change can invalidate the gesture before the pointer is up.
    // Do not hand the rest of that press to the replacement content.
    property bool interrupted: false
    readonly property bool scrubbing: pressed && !interrupted
    function cancelDrag() {
        if (!pressed) return
        interrupted = true
        dragPosition = -1
    }
    objectName: "scrollRail"
    enabled: surface.travel > 0
    hoverEnabled: true
    preventStealing: true
    cursorShape: scrubbing ? Qt.ClosedHandCursor : overGrip ? Qt.OpenHandCursor : Qt.PointingHandCursor
    Binding {
        target: rail.handle
        property: "y"
        value: rail.inset + rail.run * (rail.dragPosition >= 0 ? rail.dragPosition :
                                       Math.min(1, Math.max(0, rail.gripPosition)))
    }
    function scrub(y: real) {
        if (run <= 0) return
        const fraction = Math.min(1, Math.max(0, (y - grab - inset) / run))
        if (mapping) {
            dragPosition = fraction
            mapping.seek(fraction)
        } else surface.seek(fraction * surface.travel)
    }
    onPressed: mouse => {
        interrupted = false
        surface.stop()
        if (mouse.y >= handle.y && mouse.y <= handle.y + handle.height) {
            grab = mouse.y - handle.y
        } else {
            grab = handle.height / 2
            scrub(mouse.y)
        }
    }
    onPositionChanged: mouse => { if (scrubbing) scrub(mouse.y) }
    onReleased: dragPosition = -1
    onCanceled: dragPosition = -1
    Accessible.role: Accessible.ScrollBar
    Accessible.name: "Scroll position"
    Accessible.onIncreaseAction: { surface.stop(); surface.seek(surface.offset + surface.view.height) }
    Accessible.onDecreaseAction: { surface.stop(); surface.seek(surface.offset - surface.view.height) }
}

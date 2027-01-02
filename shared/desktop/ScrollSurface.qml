pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: surface
    required property Flickable view
    // A virtual list can refine its origin and extent as delegates arrive.
    // Its owner stops motion on a real model or layout change.
    property bool estimatedExtent: false
    property bool blocked: false
    property bool pageGestures: false
    // Single-row strips accept a vertical wheel and horizontal trackpads.
    property bool horizontal: false
    property real interfaceScale: 1
    property real endMargin: 0
    readonly property real travel: Math.max(0, endMargin + (horizontal
        ? view.contentWidth - view.width : view.contentHeight - view.height))
    readonly property real origin: horizontal ? view.originX : view.originY
    readonly property real offset: (horizontal ? view.contentX : view.contentY) - origin
    readonly property bool coasting: motion.running
    signal pageWheel(real delta, bool continuous, int phase)
    signal verticalInput()

    function stop() {
        motion.stop()
        if (view.flicking) view.cancelFlick()
    }
    function advanceTo(position: real) {
        const bounded = Math.max(origin, Math.min(origin + travel, position))
        // Creating the first or last delegates can change the very estimate
        // we just clamped to. Let ListView place the actual edge in that case.
        const list = estimatedExtent ? (view as ListView) : null
        if (list && position <= origin)
            list.positionViewAtBeginning()
        else if (list && !endMargin && position >= origin + travel)
            list.positionViewAtEnd()
        else if (horizontal)
            view.contentX = bounded
        else
            view.contentY = bounded
        if (bounded !== position) motion.stop()
    }
    function seek(distance: real) {
        motion.stop()
        advanceTo(origin + distance)
    }
    function home() {
        stop()
        seek(0)
    }
    onVisibleChanged: if (!visible) motion.stop()
    onBlockedChanged: if (blocked) motion.stop()
    onHorizontalChanged: motion.stop()
    onInterfaceScaleChanged: motion.stop()
    Connections {
        target: surface.view
        function onDragStarted() { motion.stop() }
        function onHeightChanged() { motion.stop() }
        function onWidthChanged() { motion.stop() }
        function onContentHeightChanged() { if (!surface.horizontal && !surface.estimatedExtent) motion.stop() }
        function onOriginYChanged() { if (!surface.horizontal && !surface.estimatedExtent) motion.stop() }
        function onContentWidthChanged() { if (surface.horizontal && !surface.estimatedExtent) motion.stop() }
        function onOriginXChanged() { if (surface.horizontal && !surface.estimatedExtent) motion.stop() }
    }
    WheelMotion { id: motion }
    FrameAnimation {
        running: motion.running
        onTriggered: if (motion.running) surface.advanceTo(motion.advance())
    }

    // Cover the view and any overhanging grip with a single wheel receiver.
    // Clicks and drags still reach delegates underneath.
    MouseArea {
        anchors.fill: parent
        z: 1
        acceptedButtons: Qt.NoButton
        onWheel: event => {
            event.accepted = true
            if (surface.blocked || surface.view.dragging) return
            // KWin applies device speed and direction. A wheel can carry both
            // units. Finger events keep their pixel delta, even a rounded zero.
            const angle = event.angleDelta
            const discrete = event.phase === Qt.NoScrollPhase && (angle.x !== 0 || angle.y !== 0)
            const units = discrete ? angle : event.pixelDelta
            const lateral = Math.abs(units.x) > Math.abs(units.y)
            if (surface.pageGestures && (event.phase === Qt.ScrollBegin || event.phase === Qt.ScrollEnd))
                surface.pageWheel(0, true, event.phase)
            if (!surface.horizontal && (lateral || (surface.pageGestures && (event.modifiers & Qt.ShiftModifier)))) {
                const distance = lateral ? units.x : units.y
                if (surface.pageGestures && distance)
                    surface.pageWheel(-distance, !discrete, event.phase)
                return
            }
            if (event.phase === Qt.ScrollBegin) {
                surface.stop()
                if (!surface.horizontal) surface.verticalInput()
            }
            const delta = lateral ? units.x : units.y
            if (!delta || !surface.travel) return
            if (surface.view.flicking) surface.view.cancelFlick()
            if (!surface.horizontal) surface.verticalInput()
            if (discrete) {
                const step = Application.styleHints.wheelScrollLines * 32
                motion.turn(surface.origin + surface.offset, -delta / 120 * step / surface.interfaceScale,
                            surface.origin, surface.origin + surface.travel, surface.interfaceScale)
            } else {
                motion.stop()
                surface.seek(surface.offset - delta / surface.interfaceScale)
            }
        }
    }
}

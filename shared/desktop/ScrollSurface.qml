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
    property real interfaceScale: 1
    property real endMargin: 0
    readonly property real travel: Math.max(0, view.contentHeight + endMargin - view.height)
    readonly property real offset: view.contentY - view.originY
    readonly property bool coasting: motion.running
    signal pageWheel(real delta, bool continuous, int phase)
    signal verticalInput()

    function stop() {
        motion.stop()
        if (view.flicking) view.cancelFlick()
    }
    function advanceTo(position: real) {
        const bounded = Math.max(view.originY, Math.min(view.originY + travel, position))
        // Creating the first or last delegates can change the very estimate
        // we just clamped to. Let ListView place the actual edge in that case.
        if (estimatedExtent && view instanceof ListView && position <= view.originY)
            view.positionViewAtBeginning()
        else if (estimatedExtent && view instanceof ListView && !endMargin && position >= view.originY + travel)
            view.positionViewAtEnd()
        else
            view.contentY = bounded
        if (bounded !== position) motion.stop()
    }
    function seek(distance: real) {
        motion.stop()
        advanceTo(view.originY + distance)
    }
    function home() {
        stop()
        seek(0)
    }
    onVisibleChanged: if (!visible) motion.stop()
    onBlockedChanged: if (blocked) motion.stop()
    onInterfaceScaleChanged: motion.stop()
    Connections {
        target: surface.view
        function onDragStarted() { motion.stop() }
        function onHeightChanged() { motion.stop() }
        function onWidthChanged() { motion.stop() }
        function onContentHeightChanged() { if (!surface.estimatedExtent) motion.stop() }
        function onOriginYChanged() { if (!surface.estimatedExtent) motion.stop() }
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
            const horizontal = Math.abs(units.x) > Math.abs(units.y)
            if (surface.pageGestures && (event.phase === Qt.ScrollBegin || event.phase === Qt.ScrollEnd))
                surface.pageWheel(0, true, event.phase)
            if (horizontal || (surface.pageGestures && (event.modifiers & Qt.ShiftModifier))) {
                const distance = horizontal ? units.x : units.y
                if (surface.pageGestures && distance)
                    surface.pageWheel(-distance, !discrete, event.phase)
                return
            }
            if (event.phase === Qt.ScrollBegin) {
                surface.stop()
                surface.verticalInput()
            }
            if (!units.y || !surface.travel) return
            if (surface.view.flicking) surface.view.cancelFlick()
            surface.verticalInput()
            if (discrete) {
                const step = Application.styleHints.wheelScrollLines * 32
                motion.turn(surface.view.contentY, -units.y / 120 * step / surface.interfaceScale,
                            surface.view.originY, surface.view.originY + surface.travel, surface.interfaceScale)
            } else {
                motion.stop()
                surface.seek(surface.offset - units.y / surface.interfaceScale)
            }
        }
    }
}

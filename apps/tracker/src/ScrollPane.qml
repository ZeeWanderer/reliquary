pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Motion

// One wheel handler covers both the content and the entire grip, including
// the folded portion that protrudes past the edge of the paper.
Item {
    id: pane
    required property Flickable view
    default property alias contents: viewport.data
    property bool cabinet: false
    // A sheet already has a writing margin. The tab shares it without
    // allocating an additional column or reflowing the text on overflow.
    property int paperInset: 0
    readonly property bool onPaper: paperInset > 0
    readonly property int overhang: onPaper ? 8 : 0
    readonly property real travel: Math.max(0, view.contentHeight-view.height)
    readonly property real offset: view.contentY-view.originY
    readonly property bool coasting: motion.running

    function stop() {
        motion.stop()
        if (view.flicking) view.cancelFlick()
    }
    function seek(distance: real) {
        view.contentY = view.originY + Math.max(0, Math.min(travel, distance))
    }
    function home() {
        stop()
        seek(0)
    }
    onVisibleChanged: if (!visible) motion.stop()
    Connections {
        target: pane.view
        function onDragStarted() { motion.stop() }
        function onHeightChanged() { motion.stop() }
        function onContentHeightChanged() { motion.stop() }
        function onOriginYChanged() { motion.stop() }
    }
    WheelMotion { id: motion }
    FrameAnimation {
        running: motion.running
        onTriggered: if (motion.running) pane.seek(motion.advance())
    }

    Item {
        id: viewport
        anchors.fill: parent
        anchors.rightMargin: pane.onPaper ? pane.paperInset + pane.overhang : rail.width + 4
    }

    // The full travel of either grip maps to the first and last visible positions.
    MouseArea {
        id: rail
        objectName: "scrollRail"
        anchors.right: parent.right
        width: pane.onPaper ? 18 + pane.overhang : pane.cabinet ? 24 : 16
        height: parent.height
        visible: pane.cabinet || pane.travel > 0
        enabled: pane.travel > 0
        hoverEnabled: true
        preventStealing: true
        cursorShape: pressed ? Qt.ClosedHandCursor : overGrip ? Qt.OpenHandCursor : Qt.PointingHandCursor
        readonly property bool overGrip: containsMouse && mouseY >= grip.y && mouseY <= grip.y + grip.height
        readonly property int inset: 3
        readonly property real run: Math.max(0, height - grip.height - 2*inset)
        property real grab: 0
        function scrub(y: real) {
            if (run > 0) pane.seek((y-grab-inset) * pane.travel / run)
        }
        onPressed: mouse => {
            pane.stop()
            if (mouse.y >= grip.y && mouse.y <= grip.y+grip.height) {
                grab = mouse.y-grip.y
            } else {
                grab = grip.height/2
                scrub(mouse.y)
            }
        }
        onPositionChanged: mouse => { if (pressed) scrub(mouse.y) }
        Accessible.role: Accessible.ScrollBar
        Accessible.name: pane.cabinet ? "Catalogue position" : "Scroll position"
        Accessible.onIncreaseAction: { pane.stop(); pane.seek(pane.offset + pane.view.height) }
        Accessible.onDecreaseAction: { pane.stop(); pane.seek(pane.offset - pane.view.height) }

        Loader {
            anchors.fill: parent
            sourceComponent: pane.onPaper ? paperRule : metalRail
        }

        Loader {
            id: grip
            objectName: "scrollGrip"
            visible: rail.enabled
            x: 2; width: parent.width-4
            height: Math.min(Math.max(0, rail.height-2*rail.inset),
                             Math.max(pane.cabinet ? 48 : 32, Math.min(pane.cabinet ? 82 : 54,
                                 rail.height*pane.view.height/Math.max(1,pane.view.contentHeight))))
            y: rail.inset + (pane.travel > 0 ? rail.run*Math.min(1,Math.max(0,pane.offset/pane.travel)) : 0)
            sourceComponent: pane.onPaper ? foldedTab : brassGrip
        }
        Component {
            id: paperRule
            Item {
                Rectangle { x: 12; y: 4; width: 1; height: parent.height-8; color: rail.containsMouse ? "#a66e6252" : "#4d947b5a" }
                Repeater {
                    model: 9
                    Rectangle {
                        required property int index
                        width: index % 2 ? 3 : 6; height: 1; x: 13-width
                        y: Math.round(4 + index*(rail.height-9)/8)
                        color: rail.containsMouse ? "#ad675844" : "#68947b5a"
                    }
                }
            }
        }
        Component {
            id: metalRail
            Rectangle {
                radius: 5
                border.color: pane.cabinet ? "#63796d" : "#ab8d5a"
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: pane.cabinet ? "#0e201e" : "#89734e" }
                    GradientStop { position: 0.28; color: pane.cabinet ? "#2c4a43" : "#d3bc8c" }
                    GradientStop { position: 0.8; color: pane.cabinet ? "#32534a" : "#edd6a5" }
                    GradientStop { position: 1; color: pane.cabinet ? "#517268" : "#f6eac5" }
                }
                Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/steel.png"; fillMode: Image.Tile }
                Rectangle {
                    anchors.centerIn: parent
                    height: parent.height - 12; width: pane.cabinet ? 6 : 4; radius: 3
                    color: pane.cabinet ? "#0c211e" : "#91744a"
                    border.color: pane.cabinet ? "#0c1815" : "#785f3c"
                }
                Repeater {
                    model: pane.cabinet ? Math.max(0, Math.floor((rail.height-20)/12)+1) : 0
                    Rectangle {
                        required property int index
                        x: 3; y: 10+index*12; height: 1; width: index % 5 ? 3 : 5
                        color: "#9eab8e"
                    }
                }
            }
        }
        Component {
            id: foldedTab
            Item {
                Rectangle {
                    x: 0; y: 3; width: parent.width; height: parent.height
                    radius: 3; color: "#56341a0e"
                }
                Rectangle {
                    anchors.fill: parent; topRightRadius: 4; bottomRightRadius: 4
                    topLeftRadius: 2; bottomLeftRadius: 2
                    border.color: "#21433d"
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "#668e7b" }
                        GradientStop { position: .08; color: "#437360" }
                        GradientStop { position: .68; color: "#325e52" }
                        GradientStop { position: .74; color: "#224b40" }
                        GradientStop { position: .82; color: "#467567" }
                        GradientStop { position: 1; color: "#376452" }
                    }
                    Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                    Rectangle { x: 1; y: 1; width: parent.width-4; height: 1; color: "#84fff4be" }
                    Grid {
                        anchors.centerIn: parent; anchors.horizontalCenterOffset: -3
                        columns: 2; spacing: 2
                        Repeater {
                            model: 8
                            Rectangle { width: 2; height: 2; radius: 1; color: "#e9d49f" }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent; radius: 3
                        color: rail.pressed ? "#382b1803" : rail.overGrip ? "#24fffbd0" : "transparent"
                    }
                }
            }
        }
        Component {
            id: brassGrip
            Item {
                Rectangle {
                    anchors.fill: parent; anchors.topMargin: 2; anchors.bottomMargin: -2
                    color: "#920c0a04"; radius: 4
                }
                Rectangle {
                    anchors.fill: parent; radius: 4; border.color: "#523819"
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "#987037" }
                        GradientStop { position: 0.13; color: "#fff0b8" }
                        GradientStop { position: 0.35; color: "#e7c07b" }
                        GradientStop { position: 0.82; color: "#b98947" }
                        GradientStop { position: 1; color: "#825627" }
                    }
                    Rectangle {
                        anchors.fill: parent; anchors.margins: 1; radius: 3
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#fff9de" }
                            GradientStop { position: 0.08; color: "#00ffffde" }
                            GradientStop { position: 0.9; color: "#00805a2f" }
                            GradientStop { position: 1; color: "#b15c3818" }
                        }
                    }
                    Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/steel.png"; fillMode: Image.Tile }
                    Column {
                        anchors.centerIn: parent; spacing: 2
                        Repeater {
                            model: pane.cabinet ? 5 : 3
                            Rectangle {
                                width: grip.width-6; height: 3; radius: 1; color: "#ffdfa0"
                                Rectangle { width: parent.width; height: 2; radius: 1; color: "#83572c" }
                            }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent; radius: 4
                        color: rail.pressed ? "#382b1803" : rail.overGrip ? "#44fffbd0" : "transparent"
                    }
                }
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: event => {
            event.accepted = true
            if (!pane.travel || pane.view.dragging || rail.pressed) return
            if (event.phase === Qt.ScrollBegin) pane.stop()
            // KWin applies the device's direction and speed. An unphased
            // wheel can carry both units. Count its signed angle only once.
            const angle = event.angleDelta
            const discrete = event.phase === Qt.NoScrollPhase && (angle.x || angle.y)
            const units = discrete ? angle : event.pixelDelta
            if (!units.y || Math.abs(units.x) > Math.abs(units.y)) return
            if (pane.view.flicking) pane.view.cancelFlick()
            if (discrete) {
                const step = Application.styleHints.wheelScrollLines * 32
                motion.turn(pane.offset, -angle.y / 120 * step, 0, pane.travel, 1)
            } else {
                motion.stop()
                pane.seek(pane.offset - units.y)
            }
        }
    }
}

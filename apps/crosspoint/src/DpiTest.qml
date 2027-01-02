pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

FloatingPanel {
    id: panel
    required property Session session
    required property bool suspended
    signal editStages()
    readonly property var host: session.host
    readonly property string unit: session.selectedDevice.uid
    readonly property string endpoint: session.selectedDevice.endpoint || ""
    readonly property int dpi: (session.marks("dpi/dpi") & 1) ? host.output[unit + "/appliedDpi"] ?? 0 : 0
    readonly property bool waiting: !!host.output[unit + "/waitingForMouse"]
    readonly property bool busy: !!host.output[unit + "/busy"]
    readonly property string activeName: host.active

    readonly property bool focused: !!field.Window.window?.active
    readonly property real displayScale: field.Screen.devicePixelRatio
    readonly property var table: session.edits.dpi
    property bool running: false
    property var latest: null
    property string issue: ""

    function start() {
        if (running || busy || waiting || !focused || suspended) return;
        issue = "";
        const point = host.beginAim(field.width, field.height, field.radiusOfTarget);
        dot.cx = point.x;
        dot.cy = point.y;
        running = true;
        field.forceActiveFocus();
    }
    function stop(message = "") {
        travel.stop();
        miss.stop();
        running = false;
        latest = null;
        issue = message;
        host.endAim();
    }
    function place(x, y) {
        if (!running || !focused || suspended || travel.running) return;
        const click = host.aimPress(x, y);
        if (!click.point) return;
        latest = click;
        if (click.inside) {
            miss.stop();
            toX.to = click.point.x;
            toY.to = click.point.y;
            travel.start();
        } else {
            miss.restart();
        }
    }
    function distance(delta, negative, positive) {
        const amount = Math.round(Math.abs(delta));
        return amount === 0 ? "Centered" : amount + " px " + (delta < 0 ? negative : positive);
    }
    function leaveTest() {
        if (running) stop();
        else close();
    }
    width: 948
    height: 562
    closePolicy: C.Popup.NoAutoClose
    onAboutToShow: issue = ""
    onClosed: stop()
    onFocusedChanged: if (running && !focused) stop("Test stopped · window lost focus")
    onDpiChanged: if (running) stop("Test stopped · mouse speed changed")
    onActiveNameChanged: if (running) stop("Test stopped · active profile changed")
    onWaitingChanged: if (running && waiting) stop("Test stopped · reconnect the mouse")
    onBusyChanged: if (running && busy) stop("Test stopped · applying mouse settings")
    onDisplayScaleChanged: if (running) stop("Test stopped · display scale changed")
    onXChanged: if (running) stop("Test stopped · target area moved")
    onYChanged: if (running) stop("Test stopped · target area moved")
    onUnitChanged: if (visible) close()
    onEndpointChanged: if (visible) close()
    Connections {
        target: panel.session
        function onCurrentChanged() { panel.close(); }
        function onSelectedDeviceChanged() {
            if (!panel.session.selectedDevice.online || panel.session.selectedDevice.page !== 1)
                panel.close();
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: panel.visible && !panel.suspended
        onActivated: panel.leaveTest()
    }
    Timer { id: miss; interval: 200 }
    ParallelAnimation {
        id: travel
        NumberAnimation { id: toX; target: dot; property: "cx"; duration: 50; easing.type: Easing.InOutCubic }
        NumberAnimation { id: toY; target: dot; property: "cy"; duration: 50; easing.type: Easing.InOutCubic }
    }
    component Meter: Item {
        required property string label
        required property string value
        required property string help
        width: parent.width
        height: 35
        Ink { height: parent.height; text: parent.label; color: "#cad5d7" }
        Ink { height: parent.height; anchors.right: parent.right; display: true; font.pixelSize: 16; text: parent.value }
        Help { text: parent.help }
    }
    contentItem: Item {
        Ink {
            height: 38
            text: "Test DPI  /  " + panel.session.selectedDevice.name
            width: 430
            display: true
            font.pixelSize: 18
        }
        Ink {
            x: 440
            width: 230
            height: 38
            horizontalAlignment: Text.AlignRight
            text: panel.waiting ? "Reconnect mouse" : panel.busy ? "Applying…"
                : panel.dpi ? panel.dpi + " DPI  ·  live" : "Desktop pointer"
            objectName: "testSpeed"
            Help { text: "This test uses the desktop pointer. The active profile is " + panel.activeName + "." }
        }
        Cap {
            x: 690
            width: 118
            height: 38
            text: "Edit table…"
            objectName: "testEditDpi"
            enabled: !panel.running && !panel.busy
            hint: "Edit this profile’s DPI stages. Apply saves changes even after you leave the test."
            onClicked: panel.editStages()
        }
        Cap {
            x: 815
            width: 105
            height: 38
            text: panel.running ? "Stop" : "Done"
            objectName: "exitTest"
            hint: panel.running ? "Stop the test and clear the last click. Esc." : "Return to sensitivity settings. Esc."
            onClicked: panel.leaveTest()
        }
        Well {
            y: 50
            width: 620
            height: 428
            base: "#0b1415"
            Rectangle {
                id: field
                objectName: "aimField"
                anchors.fill: parent
                anchors.margins: 6
                radius: 6
                color: "#112728"
                readonly property real radiusOfTarget: height * .026
                Repeater {
                    model: 2
                    Item {
                        id: grid
                        required property int index
                        anchors.fill: parent
                        Repeater {
                            model: grid.index ? 13 : 19
                            Rectangle {
                                required property int index
                                readonly property int tick: index - (grid.index ? 6 : 9)
                                x: grid.index ? 0 : parent.width / 2 + tick * 32
                                y: grid.index ? parent.height / 2 + tick * 32 : 0
                                width: grid.index ? parent.width : 1
                                height: grid.index ? 1 : parent.height
                                color: tick ? "#1071e1c9" : "#3071e1c9"
                            }
                        }
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: "transparent"
                    border.width: 2
                    border.color: miss.running ? "#ff856d" : "#1a3739"
                }
                Item {
                    id: dot
                    objectName: "aimPoint"
                    visible: panel.running
                    property real cx: 0
                    property real cy: 0
                    readonly property bool over: Math.hypot(pointer.mouseX - cx, pointer.mouseY - cy) <= field.radiusOfTarget
                    x: cx - width / 2
                    y: cy - height / 2
                    width: field.radiusOfTarget * 2
                    height: width
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -5
                        radius: width / 2
                        color: "transparent"
                        border.color: miss.running ? "#ff856d" : "#78eed4"
                        border.width: 2
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        color: miss.running ? "#ff856d" : dot.over ? "#50ffd4" : "#fff7db"
                    }
                }
                MouseArea {
                    id: pointer
                    anchors.fill: parent
                    enabled: panel.running
                    hoverEnabled: enabled
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.CrossCursor
                    onPressed: event => panel.place(event.x, event.y)
                }
                Column {
                    visible: !panel.running
                    anchors.centerIn: parent
                    spacing: 13
                    Ink {
                        width: 510
                        display: true
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 23
                        text: "Try your pointer speed"
                    }
                    Ink {
                        width: parent.width
                        height: 52
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                        color: "#d3e6dd"
                        font.pixelSize: 16
                        text: "Click inside the circle to move it.\nEach test follows the same path so you can compare speeds."
                    }
                    Cap {
                        objectName: "startAim"
                        width: 176
                        height: 50
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Start"
                        size: 17
                        orange: true
                        enabled: !panel.busy && !panel.waiting
                        hint: "Try the current desktop pointer. Press Esc to stop."
                        onClicked: panel.start()
                    }
                }
            }
        }
        Well {
            x: 632
            y: 50
            width: 288
            height: 428
            base: "#1a2329"
            Column {
                x: 16
                y: 14
                width: parent.width - 32
                spacing: 6
                Ink {
                    text: "Profile speeds"
                    stamp: true
                    height: 24
                }
                Ink {
                    width: parent.width
                    height: 30
                    text: panel.session.lockOwner("dpi") || panel.session.profile.title
                    font.pixelSize: 17
                    Help { text: parent.text }
                }
                Meter {
                    label: "Default"
                    objectName: "testDefault"
                    value: panel.table ? panel.table.defaultDpi + " DPI" : "—"
                    help: "The normal speed set in the profile."
                }
                Meter {
                    label: "DPI Shift"
                    value: panel.table ? panel.table.shiftDpi + " DPI" : "—"
                    help: "The speed used while holding DPI Shift."
                }
                Rectangle { width: parent.width; height: 1; color: "#49555a" }
                Ink {
                    text: "Last click"
                    height: 32
                    stamp: true
                }
                Ink {
                    objectName: "aimLocation"
                    width: parent.width
                    height: 32
                    display: true
                    font.pixelSize: 19
                    color: panel.latest?.inside === false ? "#ffc292" : "#94eed8"
                    text: !panel.latest ? "—" : panel.latest.inside ? "Inside circle" : "Outside circle"
                }
                Meter {
                    label: "Horizontal"
                    objectName: "aimHorizontal"
                    value: panel.latest ? panel.distance(panel.latest.offset.x, "left", "right") : "—"
                    help: "Horizontal distance from the center in grid pixels."
                }
                Meter {
                    label: "Vertical"
                    objectName: "aimVertical"
                    value: panel.latest ? panel.distance(panel.latest.offset.y, "above", "below") : "—"
                    help: "Vertical distance from the center in grid pixels."
                }
                Rectangle { width: parent.width; height: 1; color: "#49555a" }
                Ink {
                    height: 73
                    width: parent.width
                    font.pixelSize: 14
                    wrapMode: Text.WordWrap
                    color: "#c7d3d8"
                    text: "Plasma pointer speed and acceleration also affect how far the pointer moves."
                }
            }
        }
        Ink {
            width: 920
            y: 483
            height: 48
            text: panel.issue || (panel.running ? "Press Esc to stop." :
                  "Use the selected mouse. Edit table changes the profile only when you choose Apply.")
            color: panel.issue ? "#ffc292" : "#e7e8dc"
        }
    }
}

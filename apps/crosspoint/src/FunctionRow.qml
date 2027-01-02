pragma ComponentBehavior: Bound
import QtQuick

FloatingPanel {
    id: panel
    required property Session session
    readonly property var host: session.host
    readonly property var device: session.selectedDevice
    readonly property string uid: device.uid
    readonly property string endpoint: device.endpoint || ""
    required property int reading
    signal requested(string action, int revision)
    readonly property var outputReport: host.output
    readonly property bool available: host.connected && !!outputReport.supportsFnWatch && !!device.assignmentReady
    readonly property bool busy: !!outputReport[uid + "/fnBusy"]
    readonly property string error: outputReport[uid + "/fnError"] || ""
    readonly property bool known: host.demo || (available && reading > 0 && !error)
    readonly property bool current: !!outputReport[uid + "/fnInverted"]
    readonly property bool factory: !!outputReport[uid + "/fnDefault"]
    readonly property bool swap: known && preview === reading
    readonly property bool inverted: current !== swap
    property int preview: -1
    property Cap opener: null
    width: 574
    height: 372
    function inspect(source) {
        opener = source;
        preview = -1;
        open();
    }
    onOpened: (known ? invert : done).forceActiveFocus(Qt.TabFocusReason)
    onClosed: {
        if (opener?.visible && opener.enabled)
            opener.restoreFocus();
        opener = null;
        preview = -1;
    }
    onReadingChanged: preview = -1
    onEndpointChanged: if (visible) close()
    Connections {
        target: panel.session
        function onSelectedUidChanged() { panel.close(); }
    }
    contentItem: Item {
        Ink {
            x: 4
            height: 40
            text: "Function row"
            display: true
            font.pixelSize: 20
        }
        Ink {
            x: 200
            width: 340
            height: 40
            horizontalAlignment: Text.AlignRight
            text: panel.device.name + "   /   " + panel.device.link
            font.pixelSize: 16
        }
        Ink {
            x: 275
            width: parent.width - x - 5
            y: 46
            height: 22
            horizontalAlignment: Text.AlignRight
            text: "This host   /   All profiles"
            stamp: true
        }
        Ink {
            objectName: "fnConfirmed"
            y: 46
            x: 4
            width: 260
            height: 22
            font.pixelSize: 14
            text: panel.host.demo ? "Sample keyboard" : !panel.known ? ""
                : "Keyboard  ·  Inversion " + (panel.current ? "on" : "off") + "  ·  " + panel.outputReport[panel.uid + "/fnTime"]
            Help { text: !panel.known || panel.host.demo ? "" : panel.outputReport[panel.uid + "/fnWatch"] ?
                "Current host reading. Changes on the keyboard trigger a fresh check." :
                "Last confirmed reading. Refresh to check again." }
        }
        Well {
            y: 77
            width: parent.width
            height: 105
            base: "#152026"
            Column {
                x: 17
                y: 11
                Repeater {
                    model: 2
                    Row {
                        required property int index
                        height: 40
                        Ink {
                            height: 40
                            width: 120
                            text: parent.index ? "With Fn" : "Press alone"
                        }
                        Ink {
                            objectName: parent.index ? "fnHeld" : "fnBare"
                            width: 198
                            height: 40
                            display: true
                            font.pixelSize: 16
                            text: !panel.known ? "—" : (!!parent.index === panel.inverted ? "F1–F12" : "Secondary actions")
                        }
                    }
                }
            }
            Cap {
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                anchors.rightMargin: 15
                id: invert
                objectName: "invertFn"
                width: 155
                height: 46
                enabled: panel.known
                latched: panel.known && panel.inverted
                text: "Fn inversion"
                Accessible.role: Accessible.CheckBox
                Accessible.checked: latched
                showHint: enabled
                hint: panel.host.demo ? "Swap the two rows in the preview." : "Preview a swap. Apply affects all profiles."
                onClicked: panel.preview = panel.swap ? -1 : panel.reading
            }
        }
        Ink {
            x: 5
            objectName: "fnStatus"
            y: 198
            width: parent.width - 10
            height: 80
            verticalAlignment: Text.AlignTop
            wrapMode: Text.WordWrap
            maximumLineCount: 4
            font.pixelSize: 14
            color: panel.error ? "#ffbe87" : "#d5dbdf"
            text: panel.host.demo ? "Preview only. Secondary actions depend on the keyboard’s assignments."
                : !panel.host.connected || !panel.outputReport.supportsFnWatch ? "Restart Crosspoint to check the Fn row."
                : !panel.available ? "Wake or reconnect this keyboard, then refresh."
                : !panel.outputReport.unlocked ? "Unlock the screen to check the Fn row."
                : panel.busy ? "Checking the keyboard…"
                : panel.error || (!panel.known ? "Refresh to read this keyboard."
                : panel.swap ? "Preview. The keyboard keeps this setting for all profiles on this host after Crosspoint quits."
                : !panel.current ? "Turn on Fn inversion to use custom F-key assignments. This leaves your saved actions unchanged."
                : panel.device.savedAccess?.assignments ? "Hold Fn for ordinary F keys. Check Assignments for the active profile’s actions and status."
                : "Hold Fn for ordinary F keys. Crosspoint assignments are off.")
        }
        Row {
            y: 291
            spacing: 8
            Cap {
                objectName: "refreshFn"
                text: "Refresh"
                width: 106
                enabled: panel.available && !panel.busy && !!panel.outputReport.unlocked && !panel.host.demo
                showHint: enabled
                hint: "Discard the preview and read the keyboard."
                onClicked: panel.requested("readFn", 0)
            }
            Cap {
                objectName: "defaultFn"
                text: "Use default"
                width: 130
                enabled: panel.known && panel.inverted !== panel.factory
                hint: !panel.known ? "Read this keyboard’s default first."
                    : (enabled ? "Preview" : "Showing") + " the default. Fn inversion " + (panel.factory ? "on" : "off") + "."
                onClicked: panel.preview = panel.current !== panel.factory ? panel.reading : -1
            }
            Cap {
                objectName: "applyFn"
                text: "Apply"
                width: 150
                enabled: panel.known && panel.swap && !panel.host.demo
                // Keep the acknowledgement or recovery instructions visible
                // when the pointer stays over Apply after a click.
                showHint: enabled
                orange: enabled
                hint: "Set Fn inversion and check the result."
                onClicked: {
                    panel.requested("applyFn", panel.preview);
                    panel.preview = -1;
                }
            }
            Cap {
                id: done
                objectName: "doneFn"
                width: 136
                ivory: true
                text: panel.swap ? "Cancel" : "Done"
                hint: panel.swap ? "Discard the preview and return." : "Return without changing the Fn row."
                onClicked: panel.close()
            }
        }
    }
}

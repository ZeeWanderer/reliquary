pragma ComponentBehavior: Bound
import QtQuick

// Firmware controls and roller are diagram only. The other five round
// buttons belong to the board’s editable lighting layout.
Item {
    id: strip
    required property Session session
    required property real unit
    required property bool blocking

    readonly property var output: session.host.output
    readonly property string uid: session.selectedDevice.uid
    readonly property string checked: session.selectedDevice.online && session.host.connected
            && !output[uid + "/checkError"] ? output[uid + "/checked"] ?? "" : ""
    readonly property bool engaged: !!checked && output[uid + "/switch"] === "On"
    readonly property bool locked: !!checked && !!output[uid + "/switchLocked"]
    readonly property string switchHint: "Game Mode · Fn + Game Mode locks or unlocks this button."
        + (checked ? "\nLast checked at " + checked + " · " + output[uid + "/switch"]
                     + (locked ? " · Locked" : " · Unlocked") : "")
    Repeater {
        model: ["lightspeed", "bluetooth", "gameMode"]
        delegate: Item {
            id: statusButton
            required property int index
            required property string modelData
            objectName: "control_" + modelData
            readonly property bool fixed: strip.blocking && index < 2
            readonly property string hint: (index === 0 ? "LIGHTSPEED · Switch to the wireless receiver."
                : index === 1 ? "Bluetooth · Switch to Bluetooth." : strip.switchHint)
                + (fixed ? "\nAlways blocked in Game Mode." : "")
            Accessible.role: Accessible.Graphic
            Accessible.name: hint
            width: face.width
            height: face.height
            x: Math.round((index + 2.5) * strip.unit - width / 2)
            y: strip.height + face.row
            KeyboardKey {
                id: face
                enabled: false
                Accessible.ignored: true
                x: 0
                y: 0
                modelData: ({code: statusButton.modelData, round: true})
                unit: strip.unit
                fixedBlock: statusButton.fixed
                glow: statusButton.fixed ? "#ffcd78" : "#85ddff"
                power: statusButton.fixed || (statusButton.index === 2 && strip.engaged) ? 1 : 0
            }
            Help { text: statusButton.hint }
        }
    }
    Rectangle {
        id: roller
        width: Math.round(2.35 * strip.unit)
        height: Math.min(15, strip.unit * .5)
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: parent.right
        anchors.rightMargin: .2 * strip.unit
        radius: 3
        color: "#090c11"
        Row {
            anchors.centerIn: parent
            Repeater {
                model: Math.max(0, Math.floor((roller.width - 6) / 4))
                Rectangle {
                    width: 4
                    height: roller.height - 3
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#151a20" }
                        GradientStop { position: .35; color: "#788189" }
                        GradientStop { position: .9; color: "#252a30" }
                    }
                    Rectangle { width: 1; height: parent.height; color: "#111419" }
                }
            }
        }
        Help { text: "Volume roller" }
    }
}

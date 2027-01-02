pragma ComponentBehavior: Bound
import QtQuick

Well {
    id: lighting
    required property bool pending
    required property var names
    required property string effects
    required property var fade
    base: "#152026"

    Ink {
        x: 18
        y: 6
        height: 32
        stamp: true
        text: "Hold Brightness and press"
    }
    Repeater {
        model: ["Steady cyan", "Rainbow right", "Rainbow left", "Rainbow outward",
                "Rainbow up", "Cycle colors", "Ripple on keypress", "Breathe cyan",
                "Custom effects", "Slower / faster"]
        Item {
            id: shortcut
            required property int index
            required property string modelData
            x: index < 5 ? 18 : 252
            y: 38 + 29 * (index % 5)
            height: 29
            width: 232
            Ink {
                height: parent.height
                width: 58
                font.pixelSize: 15
                display: true
                text: shortcut.index === 9 ? "− / =" : shortcut.index === 8 ? "8 / 9" : shortcut.index
            }
            Ink {
                x: 59
                height: parent.height
                width: parent.width - x
                font.pixelSize: 14
                text: shortcut.modelData
            }
        }
    }
    Rectangle {
        x: 18
        y: 190
        width: parent.width - 36
        height: 1
        color: "#405056"
    }
    Ink {
        x: 18
        y: 196
        height: 34
        stamp: true
        text: "Saved on keyboard"
        Help {
            objectName: "storedLightingHelp"
            text: "Names appear in the order the keyboard reports them." +
                  (lighting.effects ? "\nSpecial effect IDs   " + lighting.effects : "")
        }
    }
    Ink {
        objectName: "sleepFade"
        anchors.right: parent.right
        anchors.rightMargin: 18
        y: 196
        height: 34
        font.pixelSize: 14
        color: "#c2c8ca"
        visible: !lighting.pending && typeof lighting.fade === "boolean"
        text: lighting.fade ? "Sleep fade on" : "Sleep fade off"
        Help { text: "Whether the keyboard fades its own lights before sleep." }
    }
    Repeater {
        model: 2
        Item {
            id: saved
            required property int index
            readonly property string name: lighting.names[index] ?? ""
            y: 231 + 36 * index
            x: 18
            height: 36
            width: lighting.width - 36
            Ink {
                width: 105
                height: parent.height
                color: "#c2c8ca"
                text: "Custom " + (saved.index + 1)
                font.pixelSize: 14
            }
            Ink {
                id: label
                objectName: "customEffect" + saved.index
                x: 105
                width: parent.width - x
                height: parent.height
                display: true
                color: saved.name ? "#94eed8" : "#c2c8ca"
                text: lighting.pending ? "…" : saved.name || "Name unavailable"
                Help {
                    text: saved.name || "The keyboard did not report a readable name for this effect."
                    visible: !lighting.pending && (!saved.name || label.truncated)
                }
            }
        }
    }
}

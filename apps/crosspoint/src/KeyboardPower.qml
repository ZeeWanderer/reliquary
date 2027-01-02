pragma ComponentBehavior: Bound
import QtQuick

Well {
    id: panel
    required property Session session
    required property Item footer
    signal mix(string color)
    readonly property var host: session.host
    readonly property var plan: session.power
    readonly property string uid: session.selectedDevice.uid
    readonly property bool supported: host.demo || !!session.selectedDevice.identified
    readonly property bool editable: supported && !session.powerInvalid
    readonly property bool timers: host.idleSupported || host.demo
    readonly property bool unavailable: !!host.output[uid + "/idleUnavailable"] || !timers
    readonly property string charge: host.output[uid + "/battery"] ?? session.selectedDevice.battery ?? ""
    readonly property var effects: ["dim", "fixed", "breathe"]
    readonly property var warnings: ["none", "off", "red", "pulse"]
    readonly property var delays: [0, 1, 2, 5, 10, 15]
    readonly property var offTimes: delays.concat([30, 60]).filter(n => !n || (timers ? n > plan.idle : n === plan.dark))
    readonly property var startTimes: delays.filter(n => !n || (timers ? !plan.dark || n < plan.dark : n === plan.idle))
    property string preview: "idle"
    readonly property string description: !host.powerReadable ? "Check keyboardPower in profiles.json"
        : session.powerInvalid ? "Use Reset power to start over"
        : !session.lit ? "Lighting is off in this profile"
        : preview === "dark" ? (plan.dark ? "Lights off after " + plan.dark + " min idle" : "Lights off · Timer disabled")
        : preview === "low" ? (plan.low === "none" ? "Low battery effect disabled" : "Below 15% · On battery")
        : !plan.idle ? "Inactivity effect · Timer disabled" : "After " + plan.idle + " min without input"
    function label(n) { return n ? n + " min" : "Never"; }
    function change(name, value, scene) {
        if (session.setPower(name, value))
            preview = scene;
    }
    onUidChanged: preview = "idle"
    radius: 8
    Column {
        x: 10
        y: 9
        width: panel.width - 20
        spacing: Math.max(4, Math.min(12, Math.floor((panel.height - 238) / 7)))
        enabled: panel.editable
        Ink { text: "Start after"; stamp: true; height: 17 }
        Choice {
            objectName: "idleDelay"
            destination: panel.uid
            width: parent.width
            height: 37
            labels: panel.startTimes.map(panel.label)
            current: panel.startTimes.indexOf(panel.plan.idle)
            enabled: panel.timers || panel.plan.idle > 0
            hint: !panel.timers ? "Inactivity tracking is unavailable. Choose Never to clear a saved timer."
                : "Switch lighting after this much inactivity. Choose a time before lights off."
            onChosen: index => panel.change("idle", panel.startTimes[index], "idle")
        }
        Ink { text: "When idle"; stamp: true; height: 17 }
        Row {
            width: parent.width
            spacing: 6
            Choice {
                objectName: "idleEffect"
                destination: panel.uid
                width: parent.width - (tint.visible ? 45 : 0)
                height: 37
                labels: ["Dim active effect", "Fixed", "Breathing"]
                current: panel.effects.indexOf(panel.plan.effect)
                hint: "Dim the active colors or show a single color until activity resumes."
                onChosen: index => panel.change("effect", panel.effects[index], "idle")
            }
            Cap {
                id: tint
                objectName: "idleColor"
                visible: panel.plan.effect !== "dim"
                width: 39
                height: 37
                plastic: panel.plan.color
                Accessible.name: "Inactivity color"
                hint: "Change the inactivity color · " + panel.plan.color.toUpperCase()
                onClicked: {
                    panel.preview = "idle";
                    panel.mix(panel.plan.color);
                }
            }
        }
        Ink { text: "Lights off after"; stamp: true; height: 17 }
        Choice {
            objectName: "darkDelay"
            destination: panel.uid
            width: parent.width
            height: 37
            labels: panel.offTimes.map(panel.label)
            current: panel.offTimes.indexOf(panel.plan.dark)
            enabled: panel.timers || panel.plan.dark > 0
            hint: !panel.timers ? "Inactivity tracking is unavailable. Choose Never to clear a saved timer."
                : "Turn the lights off this long after the last input. Leave the keyboard connected."
            onChosen: index => panel.change("dark", panel.offTimes[index], "dark")
        }
        Ink { text: "Below 15%"; stamp: true; height: 17 }
        Choice {
            objectName: "lowEffect"
            destination: panel.uid
            width: parent.width
            height: 37
            labels: ["Keep lighting", "Lights off", "Fixed red", "Breathing red"]
            current: panel.warnings.indexOf(panel.plan.low)
            hint: "While discharging below 15%, use this lighting until charging, recovery or lights off."
            onChosen: index => panel.change("low", panel.warnings[index], "low")
        }
    }
    Item {
        parent: panel.footer
        anchors.fill: parent
        Ink {
            objectName: "powerScope"
            y: -4
            width: parent.width - panel.width - 20
            font.pixelSize: 14
            color: panel.unavailable || !panel.editable ? "#ffb47f" : "#c4d0d6"
            text: !panel.supported ? "Power settings require a unique keyboard identity."
                : panel.session.powerInvalid ? "Unreadable power settings · Editing disabled"
                : "All profiles on this keyboard · " + (panel.host.demo ? "Preview only"
                    : panel.unavailable ? "Inactivity timers unavailable"
                    : !panel.session.live ? "Waiting for profile lighting"
                    : panel.charge || "Charge unavailable")
            Help { text: parent.text }
        }
        Row {
            y: 26
            spacing: 6
            Repeater {
                model: ["Idle", "Lights off", "Low battery"]
                Cap {
                    required property int index
                    required property string modelData
                    enabled: !panel.session.powerInvalid
                    readonly property string scene: ["idle", "dark", "low"][index]
                    objectName: "previewPower_" + scene
                    text: modelData
                    width: index === 0 ? 85 : 116
                    height: 42
                    latched: enabled && panel.preview === scene
                    hint: "Preview " + modelData.toLowerCase() + " on screen only."
                    onClicked: panel.preview = scene
                }
            }
            Cap {
                objectName: "stopLow"
                text: "Stop warning"
                visible: panel.session.saving === "low"
                height: 42
                width: 120
                hint: "Resume normal lighting until the next low battery event."
                onClicked: panel.host.perform(panel.uid, "stopLow")
            }
        }
        Item {
            width: panel.width
            height: parent.height
            anchors.right: parent.right
            enabled: panel.editable
            Ink { text: "Effect level"; stamp: true }
            Ink {
                id: intensityLabel
                anchors.right: parent.right
                text: intensity.preview + "%"
                display: true
                font.pixelSize: 14
            }
            Fader {
                id: intensity
                valueLabel: intensityLabel
                objectName: "idleLevel"
                width: parent.width
                y: 28
                height: 36
                from: 1
                to: 100
                destination: panel.uid
                acceptedValue: panel.plan.level
                Accessible.name: "Power saving brightness as a percentage of normal"
                onCommit: value => panel.change("level", value,
                    panel.preview === "low" && ["red", "pulse"].includes(panel.plan.low) ? "low" : "idle")
            }
        }
    }
}

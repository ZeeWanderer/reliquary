pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property Session session
    readonly property var host: session.host
    readonly property string unit: session.selectedDevice.uid
    readonly property var reading: host.headsetState.unit === unit ? host.headsetState : ({})
    readonly property bool busy: !!host.headsetState.busy
    readonly property var level: reading.chargeReading ?? ({})
    readonly property int percent: level.charge ?? -1
    readonly property int actual: reading.minutes ?? -1
    readonly property var options: [1, 2, 5, 10, 15, 30, 0]
    readonly property bool custom: actual >= 0 && !options.includes(actual)
    property int draft: -1
    onUnitChanged: draft = -1
    onActualChanged: draft = -1
    readonly property bool pending: actual >= 0 && draft >= 0 && draft !== actual
    readonly property int selected: pending ? draft : actual
    function delay(value) {
        return value === 0 ? "Never" : value + " min";
    }
    function refresh() {
        draft = -1;
        host.adjustHeadsetPower(unit);
    }
    Component.onCompleted: refresh()

    Well {
        id: glass
        width: parent.width
        height: 112
        base: "#0d1e21"
        readonly property bool low: panel.percent >= 0 && panel.percent <= 15 && panel.level.discharging === true
        Ink {
            x: 16
            y: 14
            display: true
            stamp: true
            text: "Headset battery"
        }
        Ink {
            objectName: "headsetCharge"
            x: 16
            y: 36
            display: true
            font.pixelSize: 28
            color: glass.low ? "#ffac7c" : "#94eed8"
            text: panel.percent < 0 ? "—" : panel.percent + "%"
        }
        Ink {
            objectName: "chargeStatus"
            anchors.right: parent.right
            anchors.rightMargin: 16
            y: 47
            display: true
            font.pixelSize: 14
            color: glass.low ? "#ffac7c" : "#aed0c9"
            text: panel.busy ? "Reading…" : panel.percent < 0 ? "Charge unavailable"
                : panel.level.estimatedHours ? "≈" + panel.level.estimatedHours + " h left"
                : ["Discharging", "Charging", "Charging", "Full"][panel.level.batteryStatus] ?? "Status unknown"
            Help {
                text: panel.percent < 0 ? panel.reading.batteryError || panel.reading.error || parent.text
                    : panel.level.estimatedHours ? "Estimated from the charge and rated battery life. Actual runtime varies with use."
                    : parent.text
            }
        }
        Row {
            x: 16
            y: 80
            spacing: 3
            Repeater {
                model: 20
                Rectangle {
                    id: segment
                    required property int index
                    width: Math.round((glass.width - 29) * (index + 1) / 20) - Math.round((glass.width - 29) * index / 20) - 3
                    height: 15
                    radius: 1
                    color: "#264345"
                    Rectangle {
                        width: Math.round(parent.width * Math.max(0, Math.min(1, panel.percent / 5 - segment.index)))
                        height: parent.height
                        radius: 1
                        color: glass.low ? "#ffac7c" : "#94eed8"
                    }
                }
            }
        }
    }
    Ink {
        y: 136
        stamp: true
        text: "Power off after"
    }
    Ink {
        objectName: "powerDelay"
        anchors.right: parent.right
        y: 132
        display: true
        font.pixelSize: 15
        color: panel.pending ? "#ffb47f" : "#94eed8"
        text: panel.actual < 0 ? "—" : panel.delay(panel.actual) + (panel.pending ? " → " + panel.delay(panel.draft) : "")
    }
    Item {
        id: keys
        width: parent.width
        y: 160
        readonly property int pitch: Math.floor((width + 6) / 4)
        Repeater {
            model: panel.custom ? panel.options.concat([panel.actual]) : panel.options
            Cap {
                required property int index
                required property int modelData
                objectName: "delay_" + modelData
                x: (index % 4) * keys.pitch
                y: index < 4 ? 0 : 49
                width: index % 4 === 3 || (modelData === 0 && !panel.custom) ? keys.width - x : keys.pitch - 6
                height: 43
                text: panel.delay(modelData)
                enabled: !panel.busy && panel.actual >= 0
                latched: panel.selected === modelData
                hint: !enabled ? "Read the current timer first."
                    : modelData === panel.actual ? "Keep the headset’s current setting."
                    : modelData === 0 ? "Leave the headset on while idle."
                    : "Power off after " + text + " without audio."
                onClicked: panel.draft = modelData === panel.actual ? -1 : modelData
            }
        }
    }
    Ink {
        objectName: "powerSummary"
        y: 264
        width: parent.width
        height: parent.height - y - 54
        wrapMode: Text.WordWrap
        maximumLineCount: 4
        font.pixelSize: 14
        color: panel.pending || panel.reading.error || (!panel.busy && panel.actual < 0) ? "#ffbd93" : "#c4d0d6"
        text: panel.busy ? "Checking the receiver…" : panel.reading.error
            || (panel.actual < 0 ? "Timer unavailable. Refresh to check the headset."
                : panel.pending ? "All profiles use this timer. Refresh discards the change."
                : panel.actual === 0 ? "The headset stays on when audio stops."
                : "The timer starts when audio stops. Switch the headset off and on again to wake it.")
        Help { text: parent.text }
    }
    Cap {
        objectName: "refreshHeadsetPower"
        anchors.bottom: parent.bottom
        width: Math.floor((parent.width - 8) / 2)
        height: 43
        text: "Refresh"
        hint: "Read the battery and timer again. Discard any unapplied delay."
        enabled: !panel.busy
        onClicked: panel.refresh()
    }
    Cap {
        objectName: "applyHeadsetPower"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: Math.ceil((parent.width - 8) / 2)
        height: 43
        text: "Apply"
        orange: enabled
        enabled: panel.pending && !panel.busy
        hint: enabled ? "Set the timer on this headset and check the result."
            : panel.busy ? "Checking the receiver…" : panel.actual < 0 ? "Refresh to read the current timer first."
            : "Choose a different delay first."
        onClicked: {
            panel.host.adjustHeadsetPower(panel.unit, panel.actual, panel.draft);
            panel.draft = -1;
        }
    }
}

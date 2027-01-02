pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: mix
    required property Session session
    signal back()
    readonly property var host: session.host
    readonly property string unit: session.selectedDevice.uid
    readonly property var levels: session.mixerLevels
    readonly property var tone: host.headsetState.unit === unit ? host.headsetState : ({})
    // The USB mixer can stay connected while the radio is asleep.
    readonly property bool away: !session.selectedDevice.online || session.selectedDevice.presence === "receiverOnly"
    readonly property bool checking: !!host.headsetState.busy
    readonly property bool unconfirmed: !!host.headsetIssues[unit + "/sidetone"]
    readonly property int actual: away || tone.error ? -1 : tone.level ?? -1
    readonly property string toneHelp: away ? "Turn on the headset in LIGHTSPEED mode, then refresh to check sidetone."
        : unconfirmed ? "Sidetone change unconfirmed. Refresh to read the headset before trying again."
        : tone.error || "Refresh to read the current sidetone level."
    property int draft: -1
    onActualChanged: draft = -1
    readonly property bool pending: actual >= 0 && draft >= 0 && draft !== actual
    onVisibleChanged: draft = -1
    onUnitChanged: draft = -1
    function refresh() {
        draft = -1;
        host.mix(unit);
        host.adjustSidetone(unit);
    }
    Cap {
        objectName: "backToAudition"
        width: 136
        height: 36
        text: "‹  Listen"
        hint: "Return to listening controls. Discard any unapplied sidetone change."
        onClicked: mix.back()
    }
    Cap {
        anchors.right: parent.right
        width: 106
        height: 36
        objectName: "refreshMixer"
        text: "Refresh"
        hint: !enabled ? "Wait for the current mixer check to finish."
            : "Read system levels and headset sidetone again. Discard any unapplied change."
        enabled: !mix.host.adjusting && !mix.checking
        onClicked: mix.refresh()
    }
    Column {
        width: parent.width
        y: 46
        spacing: 8
        Repeater {
            model: ["sink", "source", "sidetone"]
            Well {
                id: strip
                required property string modelData
                readonly property bool hardware: modelData === "sidetone"
                readonly property bool ready: hardware ? mix.actual >= 0 : modelData in mix.levels
                readonly property bool busy: hardware ? mix.checking : mix.host.adjusting
                readonly property bool muted: !!mix.levels[modelData + "Mute"]
                readonly property int level: hardware ? (mix.pending ? mix.draft : Math.max(0, mix.actual)) : mix.levels[modelData] ?? 0
                readonly property string label: hardware ? "Sidetone" : modelData === "sink" ? "Headphones" : "Microphone"
                readonly property string unavailable: busy ? "Checking " + label.toLowerCase() + "…"
                    : hardware ? mix.toneHelp : mix.levels[modelData + "Error"] || mix.levels.error || "Check the receiver and refresh."
                width: parent.width
                height: Math.floor((mix.height - 124) / 3)
                base: "#172228"
                Ink {
                    x: 13
                    y: 17
                    stamp: true
                    text: strip.label
                }
                Ink {
                    id: levelReading
                    x: 122
                    y: 14
                    objectName: strip.modelData + "Reading"
                    display: true
                    font.pixelSize: 16
                    text: strip.ready ? Math.round(fader.pressed ? fader.preview : strip.level) + "%" : "—"
                }
                Cap {
                    objectName: strip.hardware ? "applySidetone" : strip.modelData + "Mute"
                    onPressedChanged: if (!strip.hardware) mix.host.holdMixer(pressed)
                    anchors.right: parent.right
                    anchors.rightMargin: 13
                    y: 7
                    width: 95
                    height: 39
                    enabled: strip.ready && !strip.busy && (!strip.hardware || mix.pending)
                    latched: !strip.hardware && strip.muted
                    orange: latched || (strip.hardware && mix.pending)
                    text: strip.hardware ? "Apply" : latched ? "Unmute" : "Mute"
                    hint: !strip.ready || strip.busy ? strip.unavailable
                        : strip.hardware && !mix.pending ? "Move the sidetone fader to stage a change."
                        : strip.hardware ? "Change how much of your voice you hear in these headphones. The headset may remember this level."
                        : text + " the " + strip.label.toLowerCase() + " on this receiver."
                    onClicked: {
                        if (strip.hardware) {
                            mix.host.adjustSidetone(mix.unit, mix.actual, mix.draft);
                            mix.draft = -1;
                        } else {
                            mix.host.mix(mix.unit, objectName, latched ? 0 : 1);
                        }
                    }
                }
                Fader {
                    id: fader
                    valueLabel: levelReading
                    objectName: strip.modelData + "Fader"
                    x: 14
                    width: parent.width - 28
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: Math.max(2, (parent.height - 88) / 2)
                    enabled: strip.ready && !strip.busy
                    visible: strip.ready
                    Accessible.name: strip.hardware ? "Sidetone in the headset" : strip.label + " volume"
                    destination: JSON.stringify([mix.unit, strip.modelData, strip.hardware ? mix.actual : null])
                    acceptedValue: strip.level
                    onPressedChanged: if (!strip.hardware) mix.host.holdMixer(pressed)
                    onCommit: level => {
                        if (strip.hardware && enabled)
                            mix.draft = Math.round(level) === mix.actual ? -1 : Math.round(level);
                        else if (!strip.hardware && enabled && Math.round(level) !== strip.level)
                            mix.host.mix(mix.unit, strip.modelData, Math.round(level));
                    }
                }
                Ink {
                    objectName: strip.modelData + "Availability"
                    visible: !strip.ready
                    x: 14
                    width: parent.width - 28
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 14
                    text: strip.busy ? "Checking…" : strip.hardware && mix.away ? "Headset offline · Refresh after wake"
                        : "Unavailable · Refresh to retry"
                    Help { text: strip.unavailable }
                    color: "#b6c4c8"
                }
            }
        }
    }
    Ink {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 60
        objectName: "mixerStatus"
        wrapMode: Text.WordWrap
        font.pixelSize: 14
        maximumLineCount: 3
        color: mix.pending || mix.levels.error || mix.unconfirmed || mix.away || mix.tone.error ? "#ffc09a" : "#ced7dc"
        text: mix.pending ? "Sidetone   " + mix.actual + "% → " + mix.draft + "%. Apply changes the headset across profiles. Refresh cancels."
            : mix.unconfirmed && !mix.checking ? mix.toneHelp
            : mix.levels.error || (mix.away || mix.tone.error ? mix.toneHelp
            : mix.host.demo ? "Sample levels only." : "Sidetone lets you hear your voice in the headset. Volume and mute apply immediately.")
        Help { text: parent.text }
    }
}

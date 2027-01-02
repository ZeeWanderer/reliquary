pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property Session session
    required property var test
    signal back()
    signal presets(bool effects)
    readonly property var host: session.host
    readonly property bool attached: host.connected
    readonly property string uid: session.selectedDevice.uid
    readonly property var levels: session.mixerLevels
    readonly property bool receiverOnly: session.selectedDevice.presence === "receiverOnly"
    readonly property string unavailable: host.demo ? ""
        : receiverOnly ? "Turn on the headset in LIGHTSPEED mode to test the microphone."
        : !session.selectedDevice.online ? "Reconnect this headset to test the microphone."
        : !attached ? "Reconnect to the tray to test the microphone."
        : !host.output.unlocked ? "Unlock Plasma to test the microphone." : ""
    readonly property bool hasSource: "source" in levels
    readonly property bool hasTake: test.duration > 0 && !test.recording
    readonly property string recordBlock: unavailable || (test.playing ? "Stop playback before recording."
        : host.demo ? "" : host.adjusting ? "Checking microphone levels…"
        : !hasSource ? session.inputIssue || "Check the microphone connection and refresh."
        : levels.sourceMute ? (levels.source > 0 ? "Unmute the microphone to record." : "Unmute the microphone and raise mic gain to record.")
        : !levels.source ? "Raise mic gain to record." : "")
    readonly property string playBlock: unavailable || (test.recording ? "Stop recording before playback."
        : !hasTake ? "Record a take to play it back." : !volume ? "Raise the test level to hear this take." : "")
    readonly property var settings: session.voiceSettings
    readonly property int volume: session.edits.level
    property bool effects: false
    readonly property var stages: host.voiceStages.filter(s => s.key.startsWith("voiceFx") === effects)
    property int index: 0
    property bool overview: true
    property bool original: false
    readonly property var stage: stages[index] ?? stages[0]
    readonly property int configured: host.voiceStages.filter(item => settings[item.key] &&
        (item.key !== "voiceFxChorus" || settings.voiceFxSecondary)).length
    readonly property bool customized: Object.keys(session.voiceBank(effects)).some(key => key in session.local)
    readonly property bool bypass: !!settings.voiceBypass
    // Keep a selected effect and its position for A/B comparisons. Bypass
    // gates effect edits just as it gates opening that bank from Cleanup.
    readonly property bool paused: effects && bypass
    function availableControl(key) {
        if (key === "voiceFxPrimaryGain")
            return settings.voiceFxPrimary && settings.voiceFxSecondary;
        if (key.startsWith("voiceFxPrimary"))
            return key.endsWith("Mode") || settings.voiceFxPrimary;
        if (key.startsWith("voiceFxSecondary"))
            return key.endsWith("Mode") || settings.voiceFxSecondary;
        return !key.startsWith("voiceFxChorus") || settings.voiceFxSecondary;
    }
    readonly property string issue: unavailable || test.error || levels.error || (test.silent ? "No sound detected. Check the boom, mute switch and input level."
        : test.inputClipped ? "Input clipped. Reduce mic gain and record again."
        : test.clipped ? "Clipping. Lower the processed gain or enable the limiter."
        : test.playing || test.recording || host.adjusting ? "" : recordBlock)
    function configure() {
        test.configure(settings, original, volume);
    }
    onOriginalChanged: if (test) configure()
    onSettingsChanged: if (test) configure()
    onVolumeChanged: if (test) configure()
    onAttachedChanged: if (attached && uid) host.perform(uid, "micTest", 1)
    Component.onCompleted: host.perform(uid, "micTest", 1)
    Component.onDestruction: {
        test.clear();
        host.perform(uid, "micTest", 0);
    }
    VoiceScope {
        id: screen
        width: parent.width - controls.width - 24
        height: parent.height - 174
        test: panel.test
        standby: panel.unavailable ? "OFFLINE" : panel.hasTake ? "STOPPED"
            : !panel.recordBlock ? "READY" : panel.host.adjusting ? "CHECKING"
            : !panel.hasSource ? "NO INPUT" : panel.levels.sourceMute ? "MUTED" : "ZERO GAIN"
        original: panel.original
        warning: !!panel.issue
        message: panel.issue || (panel.host.demo ? "Synthetic signal only. No microphone or headphone access."
            : panel.test.recording ? "Speak for about five seconds. The test stops after 30 seconds."
            : panel.host.adjusting && !panel.test.playing ? panel.recordBlock
            : panel.hasTake && !panel.volume ? "Raise the test level to hear this take."
            : panel.bypass ? "Processing is bypassed in this profile. Your settings are preserved."
            : panel.test.playing && !panel.original && !panel.configured ? "All stages are off. Enable one to hear the difference."
            : panel.test.playing ? "Looping this take. Switch between Original and Processed to compare."
            : panel.hasTake ? "Play to hear this take on the headset. Leaving Mic discards it."
            : "Record up to 30 seconds in memory. Original and Processed switch the test playback.")
    }
    Row {
        x: 0
        y: screen.height + 12
        spacing: 7
        Cap {
            objectName: "micRecord"
            text: latched ? "Stop" : panel.host.demo ? "Simulate" : panel.hasTake ? "Record again" : "Record"
            width: Math.floor((screen.width - 14) * .36)
            latched: panel.test.recording
            orange: enabled
            enabled: latched || !panel.recordBlock
            hint: latched ? "Stop and keep this take until you leave Mic." : panel.recordBlock ||
                (panel.host.demo ? "Generate a sample tone without accessing audio devices." : "Record up to 30 seconds from this headset. A new recording replaces the previous take.")
            onClicked: latched ? panel.test.stop() : panel.test.record(panel.uid)
        }
        Cap {
            objectName: "micPlay"
            text: latched ? "Stop" : "Play loop"
            width: Math.floor((screen.width - 14) * .36)
            enabled: latched || !panel.playBlock
            latched: panel.test.playing
            hint: latched ? "Stop playback and keep this take." : panel.playBlock || "Repeat the take through the selected headphones at the test level."
            onClicked: {
                if (latched) {
                    panel.test.stop();
                    return;
                }
                panel.configure();
                panel.test.play();
            }
        }
        Cap {
            objectName: "micClear"
            text: "Clear"
            width: Math.floor((screen.width - 14) * .28)
            enabled: panel.hasTake
            hint: "Stop playback and discard the take. Keep profile settings."
            onClicked: panel.test.clear()
        }
    }
    Column {
        y: screen.height + 68
        spacing: 9
        Repeater {
            model: ["Mic gain", "Test level"]
            Item {
                id: strip
                required property int index
                required property string modelData
                readonly property bool mic: index === 0
                height: 48
                width: screen.width
                Ink {
                    height: parent.height
                    stamp: true
                    text: strip.modelData
                }
                Fader {
                    id: level
                    x: 98
                    anchors.verticalCenter: parent.verticalCenter
                    width: strip.width - 248
                    objectName: strip.mic ? "micGain" : "micLevel"
                    onPressedChanged: if (strip.mic) panel.host.holdMixer(pressed)
                    enabled: !strip.mic || (!panel.host.demo && panel.hasSource && !panel.host.adjusting)
                    destination: strip.mic ? panel.uid : panel.session.settingDestination("level")
                    acceptedValue: strip.mic ? panel.levels.source ?? 0 : panel.volume
                    Accessible.name: strip.mic ? "System microphone gain" : "Headphone test playback level"
                    onCommit: value => {
                        if (strip.mic) {
                            if (enabled && Math.round(value) !== panel.levels.source)
                                panel.host.mix(panel.uid, "source", Math.round(value));
                        } else
                            panel.session.change("level", Math.round(value));
                    }
                }
                Ink {
                    x: strip.width - 140
                    height: parent.height
                    display: true
                    font.pixelSize: 14
                    text: strip.mic && !panel.hasSource ? "—" : Math.round(level.preview) + "%"
                }
                Cap {
                    objectName: "micMute"
                    onPressedChanged: if (strip.mic) panel.host.holdMixer(pressed)
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 87
                    height: 36
                    visible: strip.mic
                    enabled: !panel.host.demo && !panel.host.adjusting
                    latched: !!panel.levels.sourceMute
                    orange: latched && enabled
                    ivory: false
                    text: !panel.hasSource ? "Refresh" : latched ? "Unmute" : "Mute"
                    hint: panel.host.demo ? "Simulation leaves system microphone controls alone."
                        : panel.host.adjusting ? "Checking microphone levels…"
                        : panel.hasSource ? text + " this system microphone for all applications."
                        : panel.session.inputIssue || "Refresh headset mixer levels."
                    onClicked: {
                        if (panel.hasSource)
                            panel.host.mix(panel.uid, "sourceMute", latched ? 0 : 1);
                        else
                            panel.host.mix(panel.uid);
                    }
                }
                Loader {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    active: !strip.mic
                    sourceComponent: SettingSource { session: panel.session; setting: "level"; width: 87; height: 36 }
                }
            }
        }
    }
    Item {
        id: controls
        anchors.right: parent.right
        width: Math.max(428, Math.min(520, parent.width * .445))
        height: Math.min(parent.height, 540)
        anchors.verticalCenter: parent.verticalCenter
        Row {
            id: menuKeys
            spacing: 6
            Cap {
                id: backKey
                objectName: "micBack"
                width: 94
                text: "‹  Listen"
                hint: "Leave the microphone test and discard the take."
                onClicked: panel.back()
            }
            Cap {
                objectName: "voicePresets"
                enabled: !panel.paused
                width: controls.width - backKey.width - resetKey.width - 2 * menuKeys.spacing
                size: 13
                text: panel.effects ? "Effect presets" : "Voice presets"
                hint: panel.paused ? "Turn off Bypass to use effect presets."
                    : "Save or apply a set of voice settings. The test recording stays in memory."
                onClicked: panel.presets(panel.effects)
            }
            Cap {
                id: resetKey
                objectName: "voiceReset"
                width: 148
                text: (panel.session.defaults ? "Reset " : "Inherit ") + (panel.effects ? "effects" : "voice")
                enabled: !panel.paused && panel.customized
                hint: panel.paused ? "Turn off Bypass to change effects."
                    : !panel.customized ? (panel.session.defaults ? "No changes to reset." : "These settings already follow Defaults.")
                    : panel.effects ? "Clear effect overrides. Keep voice cleanup and mixer levels."
                    : "Clear cleanup overrides. Keep effects and mixer levels."
                onClicked: panel.session.clearFields(Object.keys(panel.session.voiceBank(panel.effects)))
            }
        }
        Row {
            y: 54
            spacing: 6
            Repeater {
                model: ["Original", "Processed"]
                Cap {
                    required property int index
                    required property string modelData
                    objectName: index ? "voiceWet" : "voiceDry"
                    width: (controls.width - 194) / 2
                    size: 14
                    text: modelData
                    latched: panel.original === (index === 0)
                    hint: index ? "Hear the profile during test playback." : "Compare the original recording. Live input keeps its own processing."
                    onClicked: panel.original = index === 0
                }
            }
            NavigationKey {
                objectName: "voiceBypass"
                marks: panel.session.settingMarks("voiceBypass")
                activityHint: marks & 1 ? "live microphone processing is bypassed" : ""
                width: 88
                size: 14
                text: "Bypass"
                latched: panel.bypass
                hint: "Bypass processing in this profile. Live input follows the active profile and its Voice lock."
                onClicked: panel.session.change("voiceBypass", !latched)
            }
            SettingSource {
                session: panel.session
                setting: "voiceBypass"
                width: 88
                height: 44
            }
        }
        Trim { y: 110 }
        Row {
            visible: panel.overview
            y: 123
            spacing: 6
            Repeater {
                model: ["Cleanup", "Effects"]
                NavigationKey {
                    required property int index
                    required property string modelData
                    objectName: index ? "voiceEffects" : "voiceCleanup"
                    marks: panel.session.marks("headsetMic/" + (index ? "effects" : "cleanup"))
                    readonly property int configured: panel.host.voiceStages.filter(s => s.key.startsWith("voiceFx") === !!index && panel.settings[s.key] &&
                        (s.key !== "voiceFxChorus" || panel.settings.voiceFxSecondary)).length
                    width: (controls.width - 6) / 2
                    height: 36
                    enabled: !index || !panel.bypass
                    latched: panel.effects === !!index
                    text: modelData + "   ·   " + configured + " set"
                    activityHint: marks & 1 ? "processing on the live microphone" : ""
                    hint: !enabled ? "Release Bypass to use effects." : index ? "Voices, chorus, phase and room effects." : "Equalization, noise reduction, dynamics and level."
                    onClicked: {
                        panel.index = 0;
                        panel.effects = !!index;
                    }
                }
            }
        }
        Item {
            id: bank
            enabled: !panel.paused
            visible: panel.overview
            width: parent.width
            y: 168
            height: parent.height - y
            readonly property real pitch: Math.min(64, (height + 8) / Math.ceil(panel.stages.length / 2))
            Repeater {
                model: panel.stages
                Row {
                    id: pair
                    required property int index
                    required property var modelData
                    readonly property string field: modelData.key
                    readonly property bool local: field in panel.session.local ||
                        modelData.controls.some(c => c.key in panel.session.local)
                    x: index % 2 ? (bank.width + 14) / 2 : 0
                    y: Math.round(Math.floor(index / 2) * bank.pitch)
                    width: index === panel.stages.length - 1 && index % 2 === 0 ? bank.width : (bank.width - 14) / 2
                    spacing: 4
                    NavigationKey {
                        objectName: "edit_" + pair.field
                        marks: panel.session.marks("headsetMic/" + (panel.effects ? "effects/" : "cleanup/") + pair.field)
                        activityHint: marks & 1 ? "processing on the live microphone" : ""
                        width: pair.width - 58
                        height: Math.round(bank.pitch - 8)
                        size: 14
                        text: pair.modelData.name + "  ›"
                        ink: pair.local ? "#ffc38f" : "#eeeade"
                        hint: pair.modelData.help + " Open to adjust or inherit individual values."
                        onClicked: {
                            panel.index = pair.index;
                            panel.overview = false;
                        }
                    }
                    NavigationKey {
                        objectName: "toggle_" + pair.field
                        marks: panel.session.settingMarks(pair.field)
                        activityHint: marks & 1 ? "processing on the live microphone" : ""
                        width: 54
                        height: Math.round(bank.pitch - 8)
                        text: latched ? "On" : "Off"
                        latched: !!panel.settings[pair.field]
                        hint: pair.field === "voiceFxChorus" && !panel.settings.voiceFxSecondary ? "Chorus applies only to the second voice." : (latched ? "Bypass " : "Enable ") + pair.modelData.name + "."
                        onClicked: panel.session.change(pair.field, !latched)
                    }
                }
            }
        }
        Row {
            visible: !panel.overview
            y: 123
            spacing: 6
            Cap {
                objectName: "allStages"
                width: 89
                text: "‹  Stages"
                hint: "Show the full voice chain."
                onClicked: panel.overview = true
            }
            Choice {
                objectName: "voiceStage"
                enabled: !panel.paused
                width: controls.width - 259
                labels: panel.stages.map(item => item.name)
                branchMarks: panel.stages.map(item => panel.session.marks("headsetMic/" +
                    (panel.effects ? "effects/" : "cleanup/") + item.key))
                current: panel.index
                hint: panel.stage.help
                onChosen: index => panel.index = index
            }
            NavigationKey {
                objectName: "voiceToggle"
                marks: panel.session.settingMarks(panel.stage.key)
                activityHint: marks & 1 ? "processing on the live microphone" : ""
                enabled: !panel.paused
                width: 64
                text: latched ? "On" : "Off"
                latched: !!panel.settings[panel.stage.key]
                hint: (latched ? "Bypass " : "Enable ") + panel.stage.name + "."
                onClicked: panel.session.change(panel.stage.key, !latched)
            }
            Item {
                width: 88
                height: 44
                enabled: !panel.paused
                SettingSource {
                    anchors.fill: parent
                    setting: panel.stage.key
                    session: panel.session
                }
            }
        }
        Column {
            visible: !panel.overview
            enabled: !panel.paused
            y: 178
            width: parent.width
            Repeater {
                model: panel.stage.controls
                Item {
                    id: row
                    required property var modelData
                    readonly property string field: modelData.key
                    readonly property bool options: !!modelData.choices.length
                    width: controls.width
                    height: Math.min(63, Math.floor((controls.height - 178) / panel.stage.controls.length))
                    Ink {
                        width: 89
                        height: parent.height
                        font.pixelSize: 14
                        text: row.modelData.label
                    }
                    Fader {
                        id: knob
                        visible: !row.options
                        enabled: panel.availableControl(row.field)
                        opacity: enabled ? 1 : .45
                        objectName: row.options ? "" : row.field
                        x: 92
                        anchors.verticalCenter: parent.verticalCenter
                        width: row.width - 264
                        height: Math.min(parent.height, 42)
                        from: row.modelData.from === 1 && row.modelData.step > 1 ? 0 : row.modelData.from
                        to: row.modelData.to
                        stepSize: row.modelData.step
                        snapMode: Fader.SnapAlways
                        destination: panel.session.settingDestination(row.field)
                        acceptedValue: panel.settings[row.field]
                        Accessible.name: panel.session.title(row.field)
                        onCommit: value => panel.session.change(row.field, Math.max(row.modelData.from, Math.round(value)))
                    }
                    Choice {
                        visible: row.options
                        objectName: row.options ? row.field : ""
                        destination: row.options ? panel.session.settingDestination(row.field) : ""
                        x: 92
                        anchors.verticalCenter: parent.verticalCenter
                        width: row.width - 188
                        height: Math.min(38, row.height - 3)
                        labels: row.modelData.choices
                        branchMarks: labels.map((_, i) => panel.session.stored[panel.uid + "/" + row.field] ===
                            i + row.modelData.from ? 2 : 0)
                        current: panel.settings[row.field] - row.modelData.from
                        hint: panel.stage.help
                        onChosen: option => panel.session.change(row.field, option + row.modelData.from)
                    }
                    Ink {
                        visible: !row.options
                        x: row.width - 166
                        width: 76
                        height: parent.height
                        display: true
                        font.pixelSize: 13
                        text: panel.session.format(row.field, Math.max(row.modelData.from, Math.round(knob.preview)))
                    }
                    SettingSource {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        session: panel.session
                        setting: row.field
                        width: 88
                        height: 32
                    }
                }
            }
        }
        Ink {
            visible: !panel.overview && y >= 185 + panel.stage.controls.length * 63
            y: parent.height - 58
            width: parent.width
            height: 58
            font.pixelSize: 14
            color: "#c0cbd1"
            wrapMode: Text.WordWrap
            text: panel.stage.help + (panel.session.settingMarks(panel.stage.key) & 1 ? " Active on the live microphone." : "")
        }
    }
}

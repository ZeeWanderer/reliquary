pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: phones
    required property Session session
    required property var audio
    required property var microphone
    signal curves()
    signal voices(bool effects)
    // The keys edit the selected profile. A live test passes through the
    // active profile, which can be different even after the edit is saved.
    readonly property bool spatial: session.edits.spatial
    readonly property var testSpatial: session.host.output[uid + "/surroundActive"]
    // The speaker test always supplies eight channels. A stereo source can
    // currently be on the direct path with the multichannel master enabled.
    readonly property bool directStereo: !!(session.settingMarks("stereoStage") & 1) &&
        session.host.output[uid + "/listeningMode"] === "off"
    readonly property bool starting: !!session.host.output[uid + "/busy"]
    readonly property bool away: !session.selectedDevice.online || session.selectedDevice.presence === "receiverOnly"
    readonly property bool routeError: !!session.host.output[uid + "/error"]
    readonly property bool routed: !away && !session.selectedDevice.unconfirmed && !starting && session.host.connected && session.live && session.currentOutput
        && serial > 0 && typeof testSpatial === "boolean" && !routeError
    readonly property bool canTest: routed && session.edits.level > 0
    readonly property string route: away ? "Headset offline" : !session.currentOutput ? "Switching profile…" : starting ? "Starting 7.1…"
        : !session.live ? "7.1 off" : !routed ? "7.1 unavailable" : bypass ? "Bypass  /  Stereo" : "Crosspoint 7.1"
    readonly property string testHelp: away ? "Turn on the headset and switch it to LIGHTSPEED to test speakers."
        : !session.live && session.host.demo ? "Connect a headset outside the demo to test speakers."
        : !session.host.connected ? "Reconnect to the tray to test speakers."
        : session.selectedDevice.unconfirmed ? "Confirm the receiver identity to test speakers."
        : !session.currentOutput ? session.outputWait
        : starting ? "Wait for the output to start."
        : routeError ? session.host.output[uid + "/status"] || "Check the receiver and restart the 7.1 output."
        : !session.live ? "Choose Start 7.1 output on the active profile to test this headset."
        : !routed ? "Wait for the headset output before testing speakers."
        : !canTest ? "Raise Test level in Listen to hear the speakers."
        : bypass ? "Release Bypass to hear channel levels, spatial sound and profile EQ."
        : !session.activeEdit ? "Tests use " + activeProfile + ".\nYou’re editing " + session.profile.title + "."
        : "Test the active profile through Crosspoint 7.1 on this receiver."
    readonly property var angles: [0, 30, 90, 150, 180, 210, 270, 330]
    readonly property var order: [2, 1, 7, 5, 3, 4, 6, 0]
    readonly property var names: ["Center", "Front right", "Side right", "Rear right", "Bass", "Rear left", "Side left", "Front left"]
    property int current: 1
    property string failure: ""
    property bool playing: false
    enum Page { Listen, Levels, Eq, Mixer, Mic, Power, OnboardEq, Modes }
    readonly property int page: Math.max(Headphones.Listen, sectionIds.indexOf(session.deviceSection))
    readonly property var sectionIds: ["listen", "speakerLevels", "equalizer", "headsetMixer", "headsetMic", "headsetPower", "onboardEq", "speakerModes"]
    readonly property string guideTopic: page === Headphones.OnboardEq ? "equalizer" : page === Headphones.Modes ? "listen" : sectionIds[page]
    function openSection(topic) {
        const index = sectionIds.indexOf(topic);
        if (index < 0)
            return;
        session.deviceSection = topic;
        if (index === Headphones.Mixer)
            session.host.adjustSidetone(uid);
    }
    readonly property bool mixing: page === Headphones.Mixer
    Component.onCompleted: if (mixing) session.host.adjustSidetone(uid)
    readonly property string uid: session.selectedDevice.uid
    readonly property bool bypass: !!session.host.output[uid + "/bypass"]
    readonly property double serial: session.live ? (session.host.output[uid + "/serial"] || -1) : 0
    onSerialChanged: if (scan) resetTest()
    onBypassChanged: if (scan) resetTest()
    readonly property string activeProfile: session.host.active
    onActiveProfileChanged: if (scan) resetTest()
    onCanTestChanged: if (!canTest && scan) resetTest()
    onPageChanged: {
        if (!scan) return;
        wakeRead.stop();
        resetTest();
    }
    // The resident checks a sleeping radio before the editor may query it.
    // Finish a recent Refresh on the same visible page after confirmed wake.
    // Carry no draft or write request across that boundary.
    Timer {
        id: wakeRead
        interval: 5000
        property string instance
        readonly property string presence: phones.session.selectedDevice.presence ?? ""
        onPresenceChanged: {
            if (!running || presence === "receiverOnly")
                return;
            stop();
            if (presence !== "online" || !phones.visible || instance !== phones.session.selectedDevice.instance)
                return;
            if (phones.page === Headphones.Mixer)
                phones.session.host.adjustSidetone(phones.uid);
            else if (phones.page === Headphones.Power)
                phones.session.host.adjustHeadsetPower(phones.uid);
            else if (phones.page === Headphones.OnboardEq)
                phones.session.host.readHeadsetEq(phones.uid);
        }
    }
    Connections {
        target: phones.session.host
        function onHeadsetConnectionChanged(unit) {
            if (unit === phones.uid)
                phones.resetTest();
        }
        function onDeviceRefreshRequested(headsetInfoOnly) {
            if (headsetInfoOnly) {
                wakeRead.stop();
                return;
            }
            if (phones.visible && wakeRead.presence === "receiverOnly" &&
                    [Headphones.Mixer, Headphones.Power, Headphones.OnboardEq].includes(phones.page)) {
                wakeRead.instance = phones.session.selectedDevice.instance;
                wakeRead.restart();
            }
        }
    }
    function hit(n) {
        if (!canTest)
            return;
        current = n;
        failure = audio.play(order[n], volume.acceptedValue, serial);
        playing = !failure;
        fade.restart();
        if (failure)
            scan.stop();
    }
    function silence() {
        scan.stop();
        fade.stop();
        playing = false;
        audio.close();
    }
    function resetTest() {
        silence();
        failure = "";
    }
    onTestSpatialChanged: if (scan) resetTest()
    Connections {
        target: phones.audio
        function onFailed(message) {
            phones.failure = message;
            scan.stop();
            phones.playing = false;
        }
    }
    Connections {
        target: phones.session
        function onSelectedUidChanged() {
            phones.resetTest();
        }
        function onCurrentChanged() {
            phones.resetTest();
            phones.openSection("listen");
        }
    }
    Component.onDestruction: silence()
    Timer {
        id: scan
        interval: 900
        repeat: true
        onTriggered: {
            if (phones.current === 7) {
                stop();
                return;
            }
            phones.hit(phones.current + 1);
        }
    }
    Timer {
        id: fade
        interval: 490
        onTriggered: phones.playing = false
    }
    Well {
        id: scope
        visible: phones.page !== Headphones.Mic
        width: parent.width - controls.width - 22
        height: parent.height
        base: "#0c1d20"
        Ink {
            x: 20
            y: 18
            stamp: true
            display: true
            text: "Listening position"
        }
        Ink {
            anchors.right: parent.right
            anchors.rightMargin: 22
            y: 15
            display: true
            font.pixelSize: 17
            visible: phones.canTest
            text: phones.current === 4 ? "LFE" : phones.angles[phones.current] + "°"
        }
        Item {
            id: radar
            height: Math.min(scope.height - 60, scope.width - 112)
            width: height
            anchors.centerIn: parent
            readonly property real ring: height * .44
            Repeater {
                model: 4
                Rectangle {
                    required property int index
                    width: Math.round((index + 1) * radar.ring / 2)
                    height: width
                    radius: width / 2
                    color: "transparent"
                    border.color: index === 3 ? "#497d75" : "#21413e"
                    anchors.centerIn: parent
                }
            }
            Repeater {
                model: 72
                Item {
                    id: tick
                    required property int index
                    rotation: index * 5
                    anchors.centerIn: parent
                    Rectangle {
                        x: 0
                        y: -radar.ring - 10
                        width: 1
                        antialiasing: true
                        height: tick.index % 3 === 0 ? 9 : 4
                        color: "#5d9189"
                    }
                }
            }
            Repeater {
                model: phones.angles
                Item {
                    id: spoke
                    required property int index
                    required property int modelData
                    anchors.centerIn: parent
                    rotation: modelData
                    Rectangle {
                        x: 0
                        y: -radar.ring
                        width: 1
                        height: radar.ring
                        antialiasing: true
                        color: "#2b4e4c"
                    }
                    Rectangle {
                        visible: phones.canTest && spoke.index === phones.current
                        y: -radar.ring
                        width: 2
                        x: -1
                        height: radar.ring
                        antialiasing: true
                        color: phones.playing ? "#ffe7c4" : "#ff995b"
                    }
                }
            }
            Rectangle {
                anchors.centerIn: parent
                width: radar.width * .233
                height: width
                radius: width / 2
                color: "#101f22"
                border.color: "#44726b"
                Canvas {
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d");
                        ctx.reset();
                        ctx.scale(width / 100, height / 100);
                        ctx.lineWidth = 4;
                        ctx.strokeStyle = "#9be7ce";
                        ctx.beginPath();
                        ctx.arc(50, 53, 27, Math.PI, Math.PI * 2);
                        ctx.stroke();
                        ctx.fillStyle = "#9be7ce";
                        ctx.beginPath();
                        ctx.roundedRect(20, 49, 13, 23, 5, 5);
                        ctx.roundedRect(67, 49, 13, 23, 5, 5);
                        ctx.fill();
                        ctx.beginPath();
                        ctx.moveTo(45, 18);
                        ctx.lineTo(50, 11);
                        ctx.lineTo(55, 18);
                        ctx.fill();
                    }
                }
            }
            Repeater {
                model: phones.angles
                Cap {
                    required property int index
                    required property int modelData
                    property real angle: modelData * Math.PI / 180
                    x: Math.round(radar.width / 2 + Math.sin(angle) * radar.ring - width / 2)
                    y: Math.round(radar.height / 2 - Math.cos(angle) * radar.ring - height / 2)
                    width: Math.min(109, Math.floor(radar.ring * (index % 4 === 0 ? .40 : .55)))
                    height: 43
                    size: 13
                    text: phones.names[index]
                    objectName: "speaker_" + index
                    enabled: phones.canTest
                    hint: enabled ? "Play a short test tone · " + phones.names[index] + " · " + phones.route + "\n" + phones.testHelp : phones.testHelp
                    orange: enabled && phones.current === index
                    latched: orange
                    onClicked: {
                        scan.stop();
                        phones.hit(index);
                    }
                }
            }
        }
        Lamp {
            x: 19
            y: parent.height - 33
            visible: phones.canTest
            light: phones.playing ? "#9cfce3" : "#37524f"
        }
        Ink {
            x: 38
            y: parent.height - 36
            visible: phones.canTest
            text: phones.names[phones.current]
            display: true
            font.pixelSize: 13
        }
        Ink {
            objectName: "speakerRoute"
            anchors.right: parent.right
            anchors.rightMargin: 20
            y: parent.height - 36
            visible: phones.page !== Headphones.Listen
            display: true
            font.pixelSize: 13
            text: phones.failure ? "Test failed" : phones.routed && !phones.canTest ? "Test level at zero" : phones.route
            color: phones.failure ? "#ffb47f" : "#aecfc9"
            Help { text: phones.failure || phones.testHelp }
        }
    }
    Loader {
        anchors.fill: parent
        active: phones.page === Headphones.Mic
        sourceComponent: VoiceTest {
            session: phones.session
            test: phones.microphone
            onBack: phones.openSection("listen")
            onPresets: effects => phones.voices(effects)
        }
    }
    HeadsetMix {
        anchors.fill: controls
        session: phones.session
        visible: phones.mixing
        onBack: phones.openSection("listen")
    }
    Item {
        id: controls
        visible: !phones.mixing && phones.page !== Headphones.Mic
        width: Math.max(330, Math.min(476, parent.width * .34))
        anchors.right: parent.right
        height: Math.min(parent.height, 460)
        anchors.verticalCenter: parent.verticalCenter
        Row {
            width: parent.width
            spacing: 4
            Repeater {
                model: ["Listen", "Levels", "EQ", "Mixer", "Mic", "Power"]
                NavigationKey {
                    required property string modelData
                    required property int index
                    objectName: phones.sectionIds[index]
                    marks: phones.session.marks(objectName)
                    text: modelData
                    hint: ["Test directions and select stereo or spatial playback.", "Adjust individual surround channel levels.", "Edit the five headphone EQ bands.", "Adjust volume, mute or headset sidetone on this receiver.", "Compare voice settings on a short recording or start live voice input.", "Check the battery and choose when the headset powers off."][index]
                    width: Math.round((controls.width + 4) * (index + 1) / 6) - Math.round((controls.width + 4) * index / 6) - 4
                    size: width < 60 ? 13 : 14
                    height: 41
                    latched: phones.page === index || (index === Headphones.Eq && phones.page === Headphones.OnboardEq)
                             || (index === Headphones.Listen && phones.page === Headphones.Modes)
                    onClicked: phones.openSection(objectName)
                }
            }
        }
        Loader {
            width: parent.width
            height: parent.height - 54
            y: 54
            sourceComponent: {
                switch (phones.page) {
                case Headphones.Levels: return levels;
                case Headphones.Eq: return equalizer;
                case Headphones.OnboardEq: return onboard;
                case Headphones.Modes: return modes;
                case Headphones.Power: return power;
                default: return null;
                }
            }
            Component {
                id: modes
                ListeningModes {
                    session: phones.session
                    bypass: phones.bypass && phones.routed
                    onBack: phones.openSection("listen")
                }
            }
            Component {
                id: onboard
                HeadsetEq {
                    session: phones.session
                    onBack: phones.openSection("equalizer")
                }
            }
            Component {
                id: power
                HeadsetPower { session: phones.session }
            }
            Component {
                id: levels
                SpeakerLevels {
                    session: phones.session
                    canTest: phones.canTest
                    testHelp: phones.testHelp
                    onTest: channel => phones.hit(phones.order.indexOf(channel))
                }
            }
            Component {
                id: equalizer
                Equalizer {
                    session: phones.session
                    curves: phones.audio.curves
                    onCurvesRequested: phones.curves()
                    onOnboardRequested: phones.openSection("onboardEq")
                }
            }
        }
        Item {
            anchors.fill: parent
            anchors.topMargin: 57
            visible: phones.page === Headphones.Listen
            Well {
                width: parent.width
                height: 94
                base: "#0d1e21"
                Ink {
                    objectName: "speakerMode"
                    x: 16
                    y: 12
                    width: parent.width - 32
                    display: true
                    text: !phones.routed || phones.bypass ? phones.route
                        : phones.directStereo ? "Stereo  /  Direct"
                        : phones.testSpatial ? "Spatial  /  HRTF" : "Stereo  /  Downmix"
                    font.pixelSize: 19
                }
                Ink {
                    objectName: "speakerHelp"
                    x: 17
                    y: 43
                    width: parent.width - 32
                    wrapMode: Text.WordWrap
                    font.pixelSize: 14
                    maximumLineCount: 2
                    color: phones.failure ? "#ffb094" : "#a6c9c3"
                    text: phones.failure || phones.testHelp
                    Help { text: parent.text }
                }
            }
            Row {
                y: 106
                width: parent.width
                spacing: 7
                Repeater {
                    model: ["Stereo", "Spatial"]
                    NavigationKey {
                        required property int index
                        required property string modelData
                        objectName: "mode_" + index
                        marks: ((phones.session.marks("listen") & 1) && phones.routed && !phones.bypass &&
                                (phones.testSpatial && !phones.directStereo) === (index === 1) ? 1 : 0) |
                               (phones.session.stored[phones.uid + "/spatial"] === (index === 1) ? 2 : 0)
                        activityHint: marks & 1 ? "confirmed on the 7.1 output" : ""
                        latched: phones.spatial === (index === 1)
                        width: (controls.width - 7) / 2
                        height: 48
                        text: modelData
                        size: 16
                        hint: index ? "Place each channel around your head." : "Mix surround channels down to stereo."
                        onClicked: phones.session.change("spatial", index === 1)
                    }
                }
            }
            Cap {
                objectName: "bypass"
                y: 162
                height: 35
                width: 111
                text: "Bypass"
                enabled: phones.routed
                latched: phones.bypass && enabled
                hint: !enabled ? phones.testHelp : latched ? "Restore the active profile’s playback processing."
                    : "Bypass spatial processing, channel trims and EQ without switching outputs."
                onClicked: phones.session.host.perform(phones.uid, "bypass", latched ? 0 : 1)
            }
            NavigationKey {
                objectName: "speakerModes"
                marks: phones.session.marks("listen/speakerModes")
                x: 119
                y: 162
                height: 35
                width: Math.min(145, parent.width - x - 82)
                text: "Modes  ›"
                hint: "Choose a room for multichannel sound and a separate stage for stereo."
                onClicked: phones.openSection("speakerModes")
            }
            SettingSource {
                y: 166
                anchors.right: parent.right
                session: phones.session
                setting: "spatial"
            }
            Trim { y: 211 }
            Ink {
                y: 236
                stamp: true
                text: "Test level"
            }
            Ink {
                id: volumeLabel
                y: 233
                anchors.right: parent.right
                display: true
                text: Math.round(volume.preview) + "%"
            }
            SettingSource {
                y: 228
                anchors.right: parent.right
                anchors.rightMargin: 58
                session: phones.session
                setting: "level"
            }
            Fader {
                id: volume
                valueLabel: volumeLabel
                objectName: "level"
                y: 259
                width: parent.width
                destination: phones.session.settingDestination("level")
                acceptedValue: phones.session.edits.level
                onCommit: level => phones.session.change("level", level)
                Accessible.name: "Test level"
            }
            Cap {
                anchors.bottom: parent.bottom
                width: parent.width
                height: Math.min(56, parent.height - 315)
                size: 16
                objectName: "sweep"
                enabled: phones.canTest
                hint: enabled ? (scan.running ? "End the speaker test." : "Test each of the eight channels in order.") : phones.testHelp
                text: scan.running ? "Stop sweep" : "Play all positions"
                latched: scan.running
                orange: enabled
                onClicked: {
                    if (scan.running)
                        phones.silence();
                    else {
                        scan.start();
                        phones.hit(0);
                    }
                }
            }
        }
    }
}

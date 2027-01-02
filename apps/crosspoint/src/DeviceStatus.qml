pragma ComponentBehavior: Bound
import QtQuick

FloatingPanel {
    id: panel
    required property Session session
    readonly property var host: session.host
    readonly property var device: session.selectedDevice
    readonly property string unit: device.uid
    readonly property bool keyboard: device.page === 0
    readonly property bool mouse: device.page === 1
    readonly property bool headset: device.page === 2
    readonly property var output: host.output
    readonly property var details: headset && host.headsetInfo.unit === unit ? host.headsetInfo : ({})
    readonly property bool available: device.online && (headset || (host.connected && !!output.supportsDeviceInfo))
    readonly property bool reading: headset ? !!details.busy : !!output[unit + "/readingDevice"]
    property bool pending: false
    readonly property bool busy: pending || reading
    readonly property string time: (headset ? details.time : output[unit + "/deviceTime"]) || ""
    // A suspended or replaced device loses its snapshot even if the panel
    // stays open. Its slot and shortcut requests can no longer finish.
    onTimeChanged: if (!time && !headset) {
        viewSlot = 0;
        viewLighting = false;
    }
    readonly property bool known: available && !busy && time !== ""
    readonly property string liveBattery: device.online && device.presence !== "receiverOnly" ? device.battery ?? "" : ""
    // Once the live supply returns, losing it again must not resurrect
    // an older percentage from the last manual check.
    property bool allowBatterySnapshot: false
    onLiveBatteryChanged: if (liveBattery) allowBatterySnapshot = false
    readonly property string charge: liveBattery || (known && !headset && allowBatterySnapshot ? output[unit + "/deviceBattery"] ?? "" : "")
    readonly property var zones: keyboard && known ? Array.from(output[unit + "/deviceZones"] ?? []) : []
    readonly property var wholeEffects: keyboard && known ? output[unit + "/deviceWholeEffects"] : undefined
    readonly property int mode: known ? output[unit + "/deviceControl"] || 0 : 0
    readonly property int slot: known ? output[unit + "/deviceSlot"] || 0 : 0
    readonly property int count: known ? output[unit + "/deviceMemory"] || 0 : 0
    readonly property var slotStates: known && (keyboard ? count === 1 : count === 5) ? output[unit + "/deviceSlots"] ?? [] : []
    readonly property bool hasFn: known && typeof output[unit + "/deviceFn"] === "boolean"
    readonly property bool hasGame: known && typeof output[unit + "/deviceGame"] === "boolean"
    readonly property bool partial: known && !headset && (!output[unit + "/deviceFirmware"] ||
        !output[unit + "/deviceRate"] || (mouse && !output[unit + "/deviceDpi"]) ||
        !mode || (mode === 1 && slotStates.length === 0) ||
        (keyboard && (!hasFn || !hasGame || (dimmer && measured < 0) || !zones.length || wholeEffects === undefined)))
    readonly property string error: busy ? "" : (headset ? details.noiseError || details.error : output[unit + "/deviceError"]) || ""
    readonly property int noise: known && headset && !details.offline && device.presence !== "receiverOnly" &&
        typeof details.noise === "boolean" ? Number(details.noise) : -1
    readonly property bool canSetNoise: noise >= 0 && !details.applying && (host.demo || (host.connected && !!output.unlocked))
    readonly property bool watchNoise: host.connected && !host.demo &&
        ((visible && headset && available) || !!host.headsetInfo.applying)
    onWatchNoiseChanged: host.perform(unit, "headsetInfo", watchNoise ? 1 : 0)
    property int noiseDraft: -1
    readonly property bool noisePending: noise >= 0 && noiseDraft >= 0 && noiseDraft !== noise
    onNoiseChanged: noiseDraft = noise
    onCanSetNoiseChanged: if (!canSetNoise && !details.applying) noiseDraft = noise
    readonly property bool dimmer: keyboard && !!output.supportsDeviceBrightness
    readonly property bool adjusting: dimmer && !!output[unit + "/settingBrightness"]
    readonly property int measured: dimmer && known ? output[unit + "/deviceBrightness"] ?? -1 : -1
    property int draft: -1
    readonly property bool staged: measured >= 0 && draft >= 0 && draft !== measured
    onMeasuredChanged: draft = measured
    onAdjustingChanged: draft = measured
    property bool reviewing: false
    property bool copyFailed: false
    readonly property var backgroundFields: {
        const fields = {};
        if (keyboard && received && !failure) {
            for (const key of ["pattern", "baseColor", "period", "brightness", "saturation",
                               "reverse", "waveDirection", "rippleColor", "ripplePeriod"]) {
                const value = output[unit + "/slotLight/" + key];
                if (value !== undefined)
                    fields[key] = value;
            }
        }
        return fields;
    }
    readonly property string copyBlock: !backgroundFields.pattern ? "No compatible background in this slot." :
        backgroundFields.pattern === "keyboardRipple" && !output.deviceEffects
            ? "Keyboard ripple needs device effects." :
        session.lockOwner("pattern") ? "Unlock Lighting to copy into this profile." :
        session.local.syncLighting ? "Unlink this keyboard before copying." :
        !session.saved ? "Save the profile to copy lighting." : ""
    readonly property bool matching: Object.keys(backgroundFields).every(key => session.equal(session.edits[key], backgroundFields[key]))
    signal editSlot(int number, var table)
    property string inspected: ""
    readonly property string endpoint: device.endpoint || ""
    readonly property int readingSlot: output[unit + "/readingSlot"] || 0
    property int awaitingSlot: 0
    property int viewSlot: 0
    readonly property bool shortcuts: keyboard && !!output.supportsStoredLighting
    property bool viewLighting: false
    readonly property string lightingError: viewLighting ? output[unit + "/lightingError"] || "" : ""
    readonly property bool lightingPending: viewLighting && !lightingError && !(unit + "/lightingNames" in output)
    property bool showButtons: false
    onViewSlotChanged: {
        showButtons = false;
        reviewing = false;
        copyFailed = false;
        if (!viewSlot)
            awaitingSlot = 0;
    }
    // The resident publishes the reading state before starting I/O. Keep
    // only the latest selection while that acknowledgement is in flight.
    onReadingSlotChanged: {
        if (!awaitingSlot || readingSlot !== awaitingSlot)
            return;
        awaitingSlot = 0;
        if (readingSlot !== viewSlot)
            inspect(viewSlot);
    }
    readonly property var bindings: received && !failure ? output[unit + "/slotButtons"] || [] : []
    readonly property var shifted: received && !failure ? output[unit + "/slotShifted"] || [] : []
    readonly property bool hasButtons: bindings.length > 0 || shifted.length > 0
    readonly property bool canInspect: (mouse || keyboard) && !!output.supportsSlotDetails
    readonly property bool canRead: canInspect && known && mode === 1 && slotStates.length > 0
    readonly property bool received: canRead && viewSlot > 0 && !awaitingSlot && !readingSlot &&
                                     output[unit + "/slotNumber"] === viewSlot
    readonly property string failure: received ? output[unit + "/slotError"] || "" : ""
    readonly property int activating: mouse ? output[unit + "/activatingSlot"] || 0 : 0
    onActivatingChanged: if (activating) viewSlot = 0
    readonly property bool canSwitch: mouse && received && !failure && !!output.supportsSlotActivation
    readonly property string switchBlock: !canSwitch ? "" :
        slot === viewSlot ? "This slot is already active on the mouse." :
        slotStates[viewSlot - 1] !== "enabled" ? "This slot is disabled on the mouse." :
        !slot ? "Refresh to confirm the currently active slot." :
        !output[unit + "/slotSelectable"] ? "Switching requires both primary clicks and valid Default and Shift speeds." :
        output[unit + "/enabled"] || output[unit + "/waitingForMouse"] || output[unit + "/busy"] ? "Select “Use hardware” before switching slots." :
        !output.unlocked ? "Waiting for an unlocked Plasma session." : ""
    readonly property var levels: received && !failure ? Array.from(output[unit + "/slotLevels"] || [], Number) : []
    readonly property int normal: received ? output[unit + "/slotDefault"] || 0 : 0
    readonly property int shift: received ? output[unit + "/slotShift"] || 0 : 0
    readonly property bool canEdit: levels.includes(normal) && levels.includes(shift) &&
                                    levels.every((n, i) => levels.indexOf(n) === i)
    function inspect(number) {
        if (!canRead || !slotStates[number - 1])
            return;
        if (awaitingSlot) {
            viewSlot = number;
            return;
        }
        awaitingSlot = number;
        viewSlot = number;
        host.perform(unit, "readSlot", number);
    }
    function edit() {
        const number = viewSlot;
        const table = { levels: levels.slice(), defaultDpi: normal, shiftDpi: shift };
        close();
        editSlot(number, table);
    }
    width: 542
    height: headset ? 382 : mouse ? 434 : viewSlot ? 498 : dimmer || viewLighting ? 495 : 399

    // Read USB firmware even while the radio sleeps. The tray uses the
    // same receiver lock, so ask it to check for a missed wake only once
    // that read finishes. A confirmed wake gets one fresh read, never Apply.
    Timer {
        id: wakeRead
        interval: 5000
        property string unit
        property string instance
        property bool polled
        readonly property string presence: running && panel.visible && panel.available &&
            !panel.reading && !panel.details.applying ? panel.device.presence ?? "" : ""
        onPresenceChanged: if (presence) Qt.callLater(resume)
        function resume() {
            if (!presence)
                return;
            if (unit !== panel.unit || instance !== panel.device.instance) {
                stop();
                return;
            }
            if (presence === "receiverOnly" && !polled) {
                polled = true;
                panel.host.refreshHeadsetPresence();
            } else if (presence === "online") {
                stop();
                panel.host.checkHeadset(unit);
            }
        }
    }
    function read() {
        if (available && !reading) {
            if (headset) {
                wakeRead.stop();
                noiseDraft = noise;
                host.checkHeadset(unit);
                if (host.connected && !host.demo && !details.applying && device.presence === "receiverOnly") {
                    wakeRead.unit = unit;
                    wakeRead.instance = device.instance;
                    wakeRead.polled = false;
                    wakeRead.start();
                }
            } else if (!host.demo) {
                inspected = unit;
                allowBatterySnapshot = !liveBattery;
                pending = true;
                host.perform(unit, "readDevice");
            }
        }
    }
    function value(field, suffix) {
        const result = output[unit + field];
        return known && result ? result + suffix : "—";
    }
    onAboutToShow: read()
    function releaseReading() {
        wakeRead.stop();
        noiseDraft = -1;
        viewSlot = 0;
        viewLighting = false;
        if (inspected && (output.supportsSlotDetails || shortcuts))
            host.perform(inspected, "closeDevice");
        inspected = "";
    }
    onAboutToHide: releaseReading()
    onEndpointChanged: if (visible && inspected) close()
    onReadingChanged: if (reading) pending = false
    onAvailableChanged: {
        pending = false;
        if (!available)
            releaseReading();
        else if (visible)
            read();
    }
    Connections {
        target: panel.session
        function onCurrentChanged() { if (panel.reviewing) panel.close(); }
        function onSelectedUidChanged() { panel.close(); }
    }
    contentItem: Item {
        Ink {
            x: 4
            width: parent.width - 170
            height: 38
            text: panel.viewLighting ? panel.device.name + "   /   Lighting" :
                  panel.showButtons || (panel.keyboard && panel.viewSlot) ? panel.device.name + "   /   Slot " + panel.viewSlot : panel.device.name
            display: true
            font.pixelSize: 20
        }
        Ink {
            anchors.right: parent.right
            anchors.rightMargin: 5
            height: panel.charge ? 17 : 38
            stamp: true
            objectName: "deviceConnection"
            text: panel.device.presence === "receiverOnly" ? "Receiver only" : panel.device.link
            Help { text: panel.session.connectionLabel(panel.device) }
        }
        Ink {
            objectName: "deviceCharge"
            anchors.right: parent.right
            anchors.rightMargin: 5
            y: 17
            height: 21
            display: true
            font.pixelSize: 14
            visible: !!text
            text: panel.charge
            Help { text: panel.liveBattery ? "Latest battery reading for this device."
                        : "Read from the device at " + panel.time + ". Choose Refresh to check again." }
        }
        Well {
            visible: panel.headset
            width: parent.width
            y: 46
            height: 113
            base: "#152026"
            Ink {
                x: 18
                y: 7
                height: 28
                stamp: true
                text: "Firmware"
            }
            Repeater {
                model: panel.headset ? ["Headset", "USB receiver"] : []
                Row {
                    id: version
                    required property int index
                    required property string modelData
                    x: 18
                    y: 34 + 34 * index
                    Ink {
                        width: 134
                        height: 34
                        text: version.modelData
                        font.pixelSize: 14
                        color: "#c2c8ca"
                    }
                    Ink {
                        objectName: version.index ? "receiverVersion" : "headsetVersion"
                        height: 34
                        width: 342
                        display: true
                        font.pixelSize: 16
                        text: !panel.known ? "—" : version.index ? panel.details.receiver || "—" :
                              panel.device.presence === "receiverOnly" ? "Offline" :
                              panel.details.offline ? (panel.device.presence === "online" ? "Refresh to check" : "Offline") : panel.details.headset || "—"
                    }
                }
            }
        }
        Well {
            visible: panel.headset
            y: 170
            width: parent.width
            height: 82
            base: "#152026"
            Ink {
                x: 18
                y: 8
                height: 30
                text: "Mic noise reduction"
            }
            Ink {
                objectName: "noiseReading"
                x: 18
                y: 39
                height: 28
                display: true
                font.pixelSize: 14
                color: panel.noisePending ? "#ffb17b" : "#94eed8"
                text: panel.noise < 0 ? "—" : panel.noisePending ?
                    (panel.noise ? "On → Off" : "Off → On") : panel.noise ? "On" : "Off"
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Repeater {
                    model: panel.headset ? ["Off", "On"] : []
                    Cap {
                        required property int index
                        required property string modelData
                        objectName: "noise" + modelData
                        text: modelData
                        width: 90
                        enabled: panel.canSetNoise
                        latched: panel.noise >= 0 && (panel.noiseDraft < 0 ? panel.noise : panel.noiseDraft) === index
                        hint: "Choose " + modelData + " for the headset microphone. The setting applies across profiles."
                        onClicked: panel.noiseDraft = index
                    }
                }
            }
        }
        Loader {
            active: panel.viewSlot > 0
            width: parent.width
            y: 46
            height: panel.keyboard ? 323 : 259
            sourceComponent: SlotDetails { sheet: panel }
        }
        Loader {
            active: panel.viewLighting
            width: parent.width
            y: 46
            height: 320
            sourceComponent: StoredLighting {
                pending: panel.lightingPending
                names: panel.output[panel.unit + "/lightingNames"] ?? []
                effects: panel.output[panel.unit + "/specialEffects"] ?? ""
                fade: panel.output[panel.unit + "/sleepFade"]
            }
        }
        Well {
            visible: !panel.headset && !panel.viewSlot && !panel.viewLighting
            width: parent.width
            y: 46
            height: panel.mouse ? 259 : panel.dimmer ? 320 : 224
            base: "#152026"

            component RowLabel: Ink {
                x: 18
                width: 124
                height: 34
                color: "#c2c8ca"
                font.pixelSize: 14
            }
            component Value: Ink {
                x: 152
                height: 34
                width: 342
                display: true
                font.pixelSize: 16
            }
            RowLabel { visible: panel.keyboard; y: 6; text: "Fn row" }
            Value {
                visible: panel.keyboard
                objectName: "observedFn"
                y: 6
                text: !panel.hasFn ? "—" :
                      panel.output[panel.unit + "/deviceFn"] ? "Secondary actions" : "F1–F12"
                Help { text: "Pressing F1–F12 alone at the last device check. Open Keys → Fn row to check or change this host’s setting." }
            }
            RowLabel { visible: panel.keyboard; y: 38; text: "Game Mode" }
            Value {
                visible: panel.keyboard
                objectName: "observedGame"
                y: 38
                text: !panel.hasGame ? "—" :
                      (panel.output[panel.unit + "/deviceGame"] ? "On" : "Off") +
                      (panel.output[panel.unit + "/deviceLocked"] ? "   /   Switch locked" : "")
                Help { text: "The keyboard switch controls Game Mode. Press Fn + Game Mode to lock or unlock it." }
            }
            Ink {
                visible: !panel.keyboard
                x: 152
                y: 8
                height: 28
                stamp: true
                text: "Mouse"
            }
            Ink {
                visible: !panel.keyboard
                x: 333
                y: 8
                height: 28
                width: 160
                stamp: true
                text: panel.session.profile.title
                Help { text: "Saved in " + panel.session.profile.title + ", including inherited settings." }
            }
            RowLabel { visible: !panel.keyboard; y: 36; text: "Sensitivity" }
            Value {
                visible: !panel.keyboard
                objectName: "observedDpi"
                y: 36
                width: 160
                text: panel.value("/deviceDpi", " DPI")
            }
            Value {
                visible: !panel.keyboard
                objectName: "savedDpi"
                x: 333
                y: 36
                width: 160
                text: panel.keyboard || panel.headset ? "" : panel.session.edits.dpi.defaultDpi + " DPI"
                color: "#eeeade"
                Help { text: "Default speed for the profile being edited. Shift and trials can change the current speed." }
            }
            RowLabel { y: 70; text: "Report rate" }
            Value {
                objectName: "observedRate"
                y: 70
                width: 160
                text: panel.value("/deviceRate", " Hz")
            }
            Value {
                visible: !panel.keyboard
                x: 333
                y: 70
                width: 160
                text: panel.session.edits.rate + " Hz"
                color: "#eeeade"
            }
            Rectangle { x: 18; y: 111; width: parent.width - 36; height: 1; color: "#405056" }
            RowLabel { y: 120; text: "Profile mode" }
            Value {
                objectName: "observedMode"
                y: 120
                text: panel.mode === 2 ? "Software" : panel.mode !== 1 ? "—" :
                      panel.slot ? "Onboard   /   Slot " + panel.slot + " of " + panel.count : "Onboard"
            }
            RowLabel { y: 152; text: "Firmware" }
            Value {
                objectName: "observedFirmware"
                y: 152
                text: panel.value("/deviceFirmware", "")
                Help { text: "The active firmware on this device. Receiver firmware is separate." }
            }
            RowLabel { visible: panel.keyboard; y: 184; text: "Built-in effects" }
            Value {
                id: builtIn
                objectName: "observedEffects"
                readonly property var ids: panel.zones.concat(panel.wholeEffects || "").join(" ").trim().split(" ").filter(Boolean)
                visible: panel.keyboard
                y: 184
                font.family: "Lato"
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 14
                text: {
                    const names = { "0000": "Off", "0001": "Fixed", "000A": "Breathe",
                                    "000C": "Custom", "000F": "Signature", "0010": "Signature",
                                    "0015": "Cycle", "0016": "Wave", "0017": "Ripple",
                                    "0018": "Signature", "0019": "Signature", "001A": "Signature",
                                    "001B": "Signature", "001C": "Key travel" };
                    const list = [];
                    for (const id of ids) {
                        if (id === "0013") continue; // Host streaming, not a built-in pattern.
                        const name = names[id] ?? "0x" + id;
                        if (!list.includes(name)) list.push(name);
                    }
                    return list.join(", ") || "—";
                }
                Help {
                    objectName: "observedEffectsHelp"
                    text: !panel.known ? "Refresh to check this keyboard’s built-in effects." :
                        (builtIn.truncated ? builtIn.text + "\n" : "") +
                        "Firmware effects on " + panel.device.link + ". " +
                        (builtIn.ids.includes("0013") ?
                            "0013 lets the computer stream colors.\n" : "Crosspoint may render some effects itself.\n") +
                        (panel.zones.length ? panel.zones.map((ids, index) => "Zone " + (index + 1) + " IDs   " + ids).join("\n") :
                            "Individual zones unavailable") + "\n" +
                        (panel.wholeEffects === undefined ? "Whole-keyboard effects unavailable" :
                         panel.wholeEffects ? "Whole keyboard IDs   " + panel.wholeEffects : "No whole-keyboard effects")
                }
            }
            Rectangle {
                visible: panel.mouse || panel.dimmer
                x: 18
                y: panel.keyboard ? 223 : 191
                width: parent.width - 36
                height: 1
                color: "#405056"
            }
            Item {
                visible: panel.dimmer
                x: 18
                width: parent.width - 36
                y: 229
                height: 85
                Ink {
                    height: 34
                    font.pixelSize: 14
                    text: "Keyboard brightness"
                    Help { text: "Hardware level for every profile. Lighting has a separate brightness setting." }
                }
                Ink {
                    id: hardwareLevel
                    objectName: "keyboardLevel"
                    x: 160
                    height: 34
                    display: true
                    font.pixelSize: 16
                    text: panel.measured < 0 ? "Unavailable" : panel.measured + "%" +
                        (Math.round(level.preview) !== panel.measured ? "  →  " + Math.round(level.preview) + "%" : "")
                }
                Fader {
                    id: level
                    valueLabel: hardwareLevel
                    objectName: "deviceBrightness"
                    y: 36
                    x: -5
                    width: parent.width - 116
                    enabled: panel.measured >= 0 && !panel.adjusting && !!panel.output.unlocked
                    destination: JSON.stringify([panel.unit, panel.time, panel.measured])
                    acceptedValue: Math.max(0, panel.draft)
                    Accessible.name: "Keyboard brightness for all profiles"
                    onCommit: value => { if (enabled) panel.draft = Math.round(value); }
                }
                Cap {
                    objectName: "applyBrightness"
                    anchors.right: parent.right
                    y: 34
                    text: "Apply"
                    enabled: level.enabled && !level.pressed && panel.staged
                    hint: panel.measured < 0 ? "Refresh to check for a supported keyboard dimmer." :
                          !panel.output.unlocked ? "Unlock the desktop to change the keyboard level." :
                          panel.staged ? "Set the keyboard to " + panel.draft + "% and read back the result." :
                          "Move the slider to change keyboard brightness."
                    onClicked: panel.host.perform(panel.unit, "setDeviceBrightness", panel.draft)
                }
            }
            Row {
                visible: panel.mouse
                y: 198
                x: 8
                width: parent.width - 16
                Repeater {
                    model: panel.mouse ? 5 : 0
                    Item {
                        id: cell
                        required property int index
                        readonly property string slotState: panel.slotStates[index] ?? ""
                        readonly property bool current: panel.mode === 1 && panel.slot === index + 1 && slotState === "enabled"
                        width: parent.width / 5
                        height: 51
                        Ink {
                            width: parent.width
                            height: 23
                            horizontalAlignment: Text.AlignHCenter
                            stamp: true
                            text: "Slot " + (cell.index + 1)
                        }
                        Ink {
                            objectName: "onboardSlot_" + (cell.index + 1)
                            width: parent.width
                            y: 21
                            height: 26
                            horizontalAlignment: Text.AlignHCenter
                            display: true
                            font.pixelSize: 14
                            text: cell.current ? "Active" : cell.slotState === "enabled" ? "Enabled" :
                                  cell.slotState === "disabled" ? "Disabled" : "—"
                            color: cell.current ? "#94eed8" : cell.slotState === "enabled" ? "#eeeade" : "#b2babe"
                        }
                        Help {
                            text: cell.current ? "This onboard slot controls the mouse." :
                                  cell.slotState === "enabled" ? "Available when the mouse cycles through onboard profiles." :
                                  cell.slotState === "disabled" ? "The mouse skips this slot when cycling onboard profiles." :
                                  "No slot state was reported."
                        }
                    }
                }
            }
        }
        Ink {
            objectName: "deviceCheck"
            x: 4
            y: panel.height - 126
            width: parent.width - 8
            height: 48
            font.pixelSize: 14
            wrapMode: Text.WordWrap
            color: panel.error || panel.failure || panel.lightingError ? "#ffb17b" : "#d3d9dc"
            text: panel.host.demo && !panel.headset ? "Sample device. Hardware readings are unavailable." :
                  !panel.device.online ? "Wake or reconnect the device." :
                  !panel.headset && !panel.host.connected ? "Connecting to Crosspoint…" :
                  !panel.available ? "Restart Crosspoint to enable device readings." :
                  panel.activating ? "Switching to slot " + panel.activating + " and checking the mouse…" :
                  panel.busy ? "Reading the device…" :
                  panel.details.applying ? "Checking noise reduction on the headset…" :
                  panel.headset && (panel.device.presence === "receiverOnly" || (panel.known && panel.details.offline)) ?
                      (panel.device.presence === "online" ? "Headset reconnected. Refresh to check its settings." :
                       "Turn on the headset in LIGHTSPEED mode, then choose Refresh.") :
                  panel.noisePending ? (panel.host.demo ? "Apply changes the sample headset only." :
                      "Apply changes the headset for all profiles. Refresh discards the change.") :
                  panel.error ? panel.error :
                  panel.lightingError ? panel.lightingError :
                  panel.lightingPending ? "Checking stored lighting…" :
                  panel.viewLighting ? (panel.session.live ? "Select “Use hardware” for the built-in shortcuts." :
                      panel.measured === 0 ? "Brightness is at 0%. Raise it in Device to see the effects." :
                      "Use the number row while holding the keyboard’s Brightness button.") :
                  panel.headset && panel.host.demo ? "Sample headset. Changes last until the editor closes." :
                  panel.noise >= 0 && !panel.canSetNoise ? "Waiting for an unlocked Plasma session to change noise reduction." :
                  panel.failure ? panel.failure :
                  !panel.viewSlot && panel.output[panel.unit + "/slotNotice"] ? panel.output[panel.unit + "/slotNotice"] :
                  panel.viewSlot && !panel.received ? "Reading slot " + panel.viewSlot + "…" :
                  panel.reviewing ? panel.copyBlock || (panel.copyFailed ? "Could not save the background. Check the profile and try again." :
                      panel.matching ? "The profile already matches these settings." :
                      panel.session.defaults ? "Profiles inheriting these settings will change too. The slot stays intact." :
                      "The slot, typing and painted keys stay as they are.") :
                  panel.keyboard && panel.viewSlot ? "Stored key positions. A dash means no entry in this layer." :
                  panel.adjusting ? "Setting keyboard brightness and checking the result…" :
                  panel.staged ? "Apply sets the hardware level for every profile. Refresh discards the change." :
                  panel.dimmer && panel.output[panel.unit + "/brightnessNotice"] ? panel.output[panel.unit + "/brightnessNotice"] :
                  panel.measured >= 0 && !panel.output.unlocked ? "Waiting for an unlocked Plasma session to adjust brightness." :
                  panel.partial && !panel.viewSlot ? "Checked at " + panel.time + ". Refresh to retry missing readings." :
                  panel.measured >= 0 ? "Keyboard brightness affects all profiles. Profile brightness is separate." :
                  panel.showButtons && panel.canSwitch ? panel.switchBlock ||
                      "Use slot " + panel.viewSlot + " switches the mouse’s buttons, DPI and report rate immediately." :
                  panel.showButtons ? "Buttons follow the stored order. A dash means no entry in this layer." :
                  panel.canSwitch && panel.viewSlot !== panel.slot && panel.slotStates[panel.viewSlot - 1] === "enabled" ?
                      "Open Buttons to review and use this slot. Edit DPI copies the speeds into a draft." :
                  panel.viewSlot && !panel.canEdit ? "To edit, the slot needs distinct speeds and both Default and Shift." :
                  panel.viewSlot ? "Edit DPI opens a copy of these speeds. The onboard slot stays unchanged." :
                  panel.known ? "Checked at " + panel.time : "Refresh to check this device."
        }
        Cap {
            objectName: "refreshDevice"
            anchors.bottom: parent.bottom
            text: (panel.viewSlot && !panel.failure) || panel.viewLighting ? "Back" : "Refresh"
            hint: panel.reviewing ? "Return to the stored keys without copying lighting." :
                  panel.staged || panel.noisePending ? "Discard the draft and read the device again." :
                  panel.showButtons ? "Return to the stored speeds for this slot." :
                  panel.viewSlot || panel.viewLighting ? "Return to the device and refresh its readings." : "Read current values without changing any settings."
            enabled: panel.available && !panel.busy && !panel.adjusting && !panel.details.applying && (panel.headset || !panel.host.demo)
            onClicked: {
                if (panel.reviewing) {
                    panel.reviewing = false;
                    panel.copyFailed = false;
                } else if (panel.showButtons) {
                    panel.showButtons = false;
                } else {
                    panel.viewSlot = 0;
                    panel.viewLighting = false;
                    panel.read();
                }
            }
        }
        Cap {
            objectName: "copySlotLighting"
            visible: panel.keyboard && panel.received && !panel.failure && !panel.reviewing
            enabled: !!panel.backgroundFields.pattern
            width: 138
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: -74
            anchors.bottom: parent.bottom
            text: "Copy lighting…"
            hint: !panel.backgroundFields.pattern ? panel.copyBlock :
                  "Compare the slot background with " + panel.session.profile.title + "."
            onClicked: panel.reviewing = true
        }
        Cap {
            objectName: "applySlotLighting"
            visible: panel.keyboard && panel.received && !panel.failure && panel.reviewing
            enabled: !panel.copyBlock && !panel.matching
            width: 138
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: 74
            anchors.bottom: parent.bottom
            text: "Apply to profile"
            hint: panel.copyBlock || (panel.matching ? "The settings already match." :
                  "Copy the listed settings to " + panel.session.profile.title + ". Undo restores the previous settings.")
            onClicked: panel.copyFailed = !panel.session.applyFields(panel.backgroundFields)
        }
        Cap {
            objectName: "lightingShortcuts"
            visible: panel.shortcuts && !panel.viewSlot && !panel.viewLighting
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: panel.canInspect ? 69 : 0
            width: 128
            text: "Light shortcuts…"
            enabled: panel.known && !panel.staged && !panel.adjusting
            hint: panel.staged ? "Apply or refresh brightness before checking shortcuts." :
                  "Show the keyboard’s lighting shortcuts and check the names of saved effects."
            onClicked: {
                panel.viewLighting = true;
                panel.host.perform(panel.unit, "readStoredLighting");
            }
        }
        Cap {
            objectName: "slotDetails"
            visible: panel.canInspect && !(panel.keyboard && panel.viewSlot) && !panel.viewLighting && !panel.showButtons && !panel.failure
            width: panel.viewSlot || panel.shortcuts ? 128 : 176
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: panel.viewSlot ? 69 : panel.shortcuts ? -69 : 0
            anchors.bottom: parent.bottom
            text: panel.viewSlot ? "Edit DPI…" : "Slot details…"
            enabled: panel.canRead && !panel.staged && !panel.adjusting && (!panel.viewSlot || panel.canEdit)
            hint: panel.staged ? "Apply or refresh brightness before reading a slot." :
                  !panel.canRead ? "Requires an onboard profile directory in onboard mode." :
                  panel.keyboard ? "Read the stored lighting and key assignments without changing them." :
                  !panel.viewSlot ? "View saved mouse profiles without activating them." :
                  "Review a copy in the DPI editor before applying it."
            onClicked: {
                if (!panel.viewSlot)
                    panel.inspect(panel.slot || 1);
                else
                    panel.edit();
            }
        }
        Cap {
            objectName: "activateSlot"
            visible: panel.showButtons && panel.canSwitch
            // A second click on Buttons must never switch the mouse.
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: 69
            anchors.bottom: parent.bottom
            width: 128
            text: panel.slot === panel.viewSlot ? "Active slot" : "Use slot " + panel.viewSlot
            enabled: visible && !panel.switchBlock
            hint: panel.switchBlock || "Switch the mouse to these saved settings. To switch back, use slot " + panel.slot + "."
            onClicked: panel.host.perform(panel.unit, "activateSlot", panel.viewSlot)
        }
        Cap {
            objectName: "slotButtons"
            visible: panel.mouse && panel.viewSlot > 0 && !panel.showButtons && !panel.failure
            enabled: panel.hasButtons
            width: 128
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: -69
            anchors.bottom: parent.bottom
            text: "Buttons…"
            hint: enabled ? "Compare stored button actions with the G-Shift layer." : "No button entries available."
            onClicked: panel.showButtons = true
        }
        Cap {
            objectName: "applyNoise"
            visible: panel.headset
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            text: "Apply"
            enabled: panel.canSetNoise && panel.noisePending
            orange: enabled
            // The pointer stays here through readback. Leave the result visible.
            showHint: enabled
            hint: "Set noise reduction on this headset and check the result. The software filters stay unchanged."
            onClicked: panel.host.checkHeadset(panel.unit, panel.noise, panel.noiseDraft)
        }
        Cap {
            objectName: "doneDevice"
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            text: panel.staged || panel.noisePending ? "Cancel" : "Done"
            enabled: !panel.adjusting && !panel.activating && !panel.details.applying
            hint: panel.noisePending ? "Discard the noise reduction change." :
                  panel.staged ? "Discard the staged keyboard brightness." : "Close device details."
            ivory: !panel.noisePending
            onClicked: panel.close()
        }
    }
}

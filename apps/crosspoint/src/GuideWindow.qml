pragma ComponentBehavior: Bound
import QtQuick

ToolWindow {
    id: guide
    required property Session session
    required property string blocked
    signal visit(string topic)
    objectName: "guideWindow"
    caption: "Device guide"
    role: session.host.demo ? "" : "guide"
    minimumWidth: 790
    minimumHeight: 600
    opening: Qt.size(904, 646)

    // A bookmark names a destination. Changing the order of the tour or
    // connecting the same product over USB must not change its meaning.
    readonly property var device: session.selectedDevice
    readonly property string product: session.guideProduct
    readonly property bool finished: session.guidePosition === "done"
    readonly property var chapters: {
        const common = ["profiles", "active", "settings", "alerts", "gameAccess", "receivers", "diagnostics"];
        if (!device.online)
            return ["devices", ...common];
        switch (device.page) {
        case 0: return ["groups", "patterns", "typing", "power", "assign", "gameMode", "keyboardDevice", ...common];
        case 1: return ["dpi", "table", "buttons", "mouseDevice", ...common];
        case 2: return ["listen", "speakerLevels", "equalizer", "headsetMixer", "headsetMic", "headsetPower", "headsetDevice", ...common];
        default: return ["devices", ...common];
        }
    }
    property string requested: ""
    readonly property int position: Math.max(0, chapters.indexOf(requested))
    readonly property string topic: chapters[position]
    readonly property bool last: position === chapters.length - 1
    readonly property var entry: book[topic]
    property bool unsaved: false
    function open(context) {
        if (context || !visible)
            requested = context || session.guidePosition;
        present(false);
    }
    onProductChanged: {
        unsaved = false;
        requested = session.host.guides[product] ?? "";
    }
    function bookmark(key) {
        unsaved = !session.host.bookmarkGuide(product, key);
    }
    function select(index, restart = false) {
        if (index < 0 || index >= chapters.length)
            return;
        requested = chapters[index];
        if (!finished || restart)
            bookmark(requested);
    }
    function complete() {
        if (!finished)
            bookmark("done");
        if (!unsaved)
            close();
    }
    Shortcut { sequence: "Escape"; onActivated: guide.close() }
    Shortcut { sequences: ["Left", "Up", "PgUp"]; onActivated: guide.select(guide.position - 1) }
    Shortcut { sequences: ["Right", "Down", "PgDown"]; onActivated: guide.select(guide.position + 1) }
    Shortcut { sequence: "Home"; onActivated: guide.select(0) }
    Shortcut { sequence: "End"; onActivated: guide.select(guide.chapters.length - 1) }

    // Keep reading the guide independent of loading the destination.
    // Only the explicit Open action asks the editor to navigate.
    readonly property var book: ({
        devices: ["Devices", "Find your device", "Choose device",
            "Connect your device or wake it if it’s asleep.",
            "Open Devices and search by model or by your own name for the device.",
            "Choose Offline to include disconnected keyboards. You can revoke saved access even while a keyboard is unplugged."],
        groups: ["Key colors", "Paint a group or a single key", "Open Keys",
            "Choose Background for the whole board or a group such as Movement for just those keys.",
            "Click or drag to select keys. Shift adds keys and Ctrl+click toggles one. By color selects matching keys.",
            "Mix RGB accepts hex colors and saves swatches across profiles. Right-click a key to clear its color."],
        patterns: ["Lighting effects", "Animate the background", "Open Effects",
            "Choose an effect and adjust its timing. Painted keys keep their colors.",
            "Choose Animations to open the timeline. Preview your sequence before applying it.",
            "Edits apply when this profile is active. Choose Use hardware to release this keyboard."],
        typing: ["Typing", "Light the keys you press", "Open Typing",
            "Choose Desktop for everyday typing. Keep it active with lighting above zero.",
            "Pick Echo for a fading press or Ripple for a wave. Off stops reacting and keeps your settings.",
            "Typing reacts in all apps, including password fields. Forget typing stops it across profiles and keeps lighting."],
        power: ["Keyboard power", "Dim the keyboard when idle", "Open Power",
            "Choose how long to wait before dimming and when to switch the lights off.",
            "Use the previews to compare inactivity and low battery colors without waiting.",
            "With live lighting on, these rules apply to this keyboard across profiles. Activity restores the active lighting."],
        assign: ["Function keys", "Assign an action to F1–F12", "Open assignments",
            "Choose a key and an action, or drag an action to a key. Right-click a key for options.",
            "Assign Hold for G-Shift to a key or enable Shared G-Shift to use another device’s selector. Edit the keys under G-Shift.",
            "Review the bindings before enabling assignments. Use Fn row to check which actions need Fn."],
        gameMode: ["Game Mode", "Block distracting keys", "Open Game Mode",
            "Click a key to block or allow it. Right-click to inherit. Revert restores the choices you opened.",
            "Sync keyboard replaces the existing list, which can’t be read back. Review it before confirming.",
            "Refresh checks the switch. Fn + Game Mode locks or unlocks it. Blocks apply while the switch is on."],
        dpi: ["Sensitivity", "Set the normal and Shift speeds", "Open sensitivity",
            "Choose a speed on the rail. Drag it or use Left and Right to adjust. Delete removes a speed unless it’s assigned to Shift.",
            "Preview another speed with DPI − or DPI + under the mouse. Choose Set as Shift to keep your normal speed.",
            "Test DPI shows where each click lands. DPI changes apply when this profile is active. Use hardware restores the mouse’s settings."],
        table: ["DPI stages", "Edit all speeds together", "Open DPI table",
            "Add, remove or edit up to five stages. Values move in 50 DPI steps.",
            "Mark Default and Shift before applying. The roles follow the speeds when the table sorts.",
            "Save a DPI set to reuse the stages in another profile. Button assignments and report rate stay separate."],
        buttons: ["Mouse buttons", "Assign mouse controls", "Open Buttons",
            "Choose a bank for the DPI buttons, G4, G5, G9 or the wheel. Choose Pass through to keep the software mapping, or Actions to assign a shortcut or macro.",
            "Assign Hold for G-Shift on Primary or enable Shared G-Shift to use another device’s selector. Edit buttons under G-Shift.",
            "On the DPI rail, Apply DPI and choose Use buttons and rate. Stop software control restores onboard assignments and polling."],
        listen: ["Listening", "Try a surround mix", "Open Listen",
            "Choose Start 7.1 output. Select Spatial on the active profile, set a low test level and click a speaker.",
            "To use the same mix for game audio, select Crosspoint 7.1 in the game or Plasma’s mixer.",
            "Under Modes, choose a room for surround and a stage for stereo. Surround takes priority when both play. Use Bypass to compare."],
        speakerLevels: ["Speaker levels", "Balance the eight channels", "Open Levels",
            "Choose Start 7.1 output. Test one speaker and compare it with the opposite side.",
            "Adjust the individual levels and listen again. Keep the test level low while comparing.",
            "The channel balance belongs to the profile you are editing."],
        equalizer: ["Equalizer", "Shape the headset sound", "Open EQ",
            "Choose a preset or adjust the five bands. Save a mix under My curves for another profile.",
            "Onboard EQ shows the headset’s current and saved curves. Amber profile gains differ from the saved EQ.",
            "Bypass skips software processing. It leaves the headset’s own EQ in place."],
        headsetMixer: ["Mixer", "Check output and mic levels", "Open Mixer",
            "Check the selected receiver before changing volume, mute or microphone gain.",
            "Sidetone sends your own voice back to your headphones. Start low and listen before raising it.",
            "These controls affect the device or system mixer across profiles."],
        headsetMic: ["Microphone", "Check your voice before a call", "Open Mic",
            "Unmute the boom and record a short test. Compare the original take with your cleanup and effects.",
            "Use Bypass to listen without voice processing. Leaving Mic clears the test recording.",
            "For live audio, start voice input and select Crosspoint Voice as the microphone in your chat app."],
        headsetPower: ["Headset power", "Check the shutdown timer", "Open Power",
            "Turn on the headset and check its battery reading and current delay.",
            "Choose the delay after playback stops. Never disables automatic shutdown.",
            "Apply changes the headset itself across profiles. Refresh to check the current delay again."],
        keyboardDevice: ["Device details", "Check the keyboard", "Open Device",
            "Check the Fn row, Game Mode switch and firmware. Wake the keyboard and refresh if a reading is missing.",
            "Keyboard brightness affects every profile. Move the slider and press Apply to change the hardware level.",
            "In onboard mode, Slot details lets you compare the stored lighting with your profile before copying it."],
        mouseDevice: ["Device details", "Compare onboard DPI stages", "Open Device",
            "Check your current speed and report rate against the edited profile.",
            "In onboard mode, open Slot details and choose a slot to inspect. This leaves the active slot alone.",
            "Choose Edit DPI to review a copy. Apply changes the software profile and keeps the onboard settings intact."],
        headsetDevice: ["Device details", "Check the receiver and headset", "Open Device",
            "If only the receiver answers, check the headset light. Blue means Bluetooth. Use the left earcup’s Bluetooth button to switch to LIGHTSPEED (cyan), then refresh.",
            "When supported, choose On or Off under Mic noise reduction. Apply sets the headset for all profiles.",
            "Refresh discards the draft. The software filters under Mic are separate."],
        profiles: ["Profiles", "Change a setting across games", "Open profiles",
            "In Editing, choose Defaults and change the setting once. Desktop and games inherit it unless customized.",
            "Use Keep to fix a value or Inherit to follow Defaults again. Live controls follow the active profile.",
            "To reset just one feature, open Profile settings, then Changes and By feature. Review the list before clearing it."],
        active: ["Game switching", "Follow a game automatically", "Open Active",
            "Use Editing to create a profile and match an installed game or desktop app.",
            "Choose Follow games in Active. KWin reports the foreground app. Desktop is the fallback.",
            "A pin overrides game switching. Clear it to follow the game in focus or use Desktop if Follow games is off."],
        settings: ["Startup", "Keep Crosspoint in the tray", "Open Settings",
            "Choose Start at login to run the tray service when you sign in.",
            "Close to tray keeps the active profile running when the editor closes. Open Crosspoint again to show the editor.",
            "Ctrl+Q quits the service. Saved keyboard permissions can resume on launch. Mouse trials and virtual audio need a new start."],
        alerts: ["Notifications", "Choose desktop alerts", "Open Notifications",
            "Turn on Desktop notifications to choose which changes appear in Plasma.",
            "Choose mouse speed and report rate alerts, low battery warnings or headset output changes.",
            "Turn off Desktop notifications to pause all alerts. Crosspoint remembers your choices."],
        gameAccess: ["Game lighting", "Choose who can light the keys", "Open game settings",
            "Connect a game in Keys → Games → Setup. Restart the game, apply lighting and activate the game profile.",
            "Settings → Games shows when Crosspoint receives updates. Turn off a game to return to your profile lighting.",
            "For LED SDK, allow the game in Settings → Games. Turn on Follow games in General, choose Apply lighting on the keyboard and focus the game."],
        receivers: ["Receivers", "Check LIGHTSPEED pairings", "Open Receivers",
            "Compare mouse and keyboard pairings with the devices Linux detects. Sleeping devices keep their slots. For a headset, open Device instead.",
            "For sharing, look for a keyboard receiver with multiple slots. Check mouse compatibility in G HUB’s Device Pairing Tool.",
            "Slot count shows capacity. If a device is missing, wake it and refresh. During a firmware update, wait for it to finish."],
        diagnostics: ["Diagnostics", "Find out why nothing changed", "Open diagnostics",
            "Compare Editing and Active. Open Devices to check the current connection.",
            "In Diagnostics, compare saved permissions with the live state. A saved effect alone does not enable access.",
            "Record changes, repeat the action and press Stop. Review the report before copying it."]
    })

    Item {
        parent: guide.workArea
        anchors.centerIn: parent
        // Keep the bottom keys inside the four corner screws.
        width: Math.min(parent.width - 40, 1110)
        height: Math.min(parent.height, 665)
        Item {
            id: directory
            width: Math.round(parent.width * .265)
            height: parent.height
            Ink {
                width: parent.width
                height: 32
                horizontalAlignment: Text.AlignHCenter
                text: guide.product
                stamp: true
                Help { text: guide.device.name }
            }
            Column {
                width: parent.width
                y: 40
                spacing: 5
                Repeater {
                    model: guide.chapters
                    Cap {
                        required property string modelData
                        required property int index
                        objectName: "guide_" + modelData
                        width: directory.width
                        height: Math.min(51, Math.floor((directory.height - 40 + 5) / guide.chapters.length) - 5)
                        text: guide.book[modelData][0]
                        hint: guide.book[modelData][1]
                        latched: index === guide.position
                        Accessible.role: Accessible.PageTab
                        Accessible.selected: latched
                        onClicked: guide.select(index)
                    }
                }
            }
        }
        Item {
            anchors.left: directory.right
            anchors.leftMargin: 18
            anchors.right: parent.right
            height: parent.height
            Well {
                id: screenWell
                width: parent.width
                height: parent.height - 62
                base: "#122026"
                Ink {
                    id: modelName
                    x: 24
                    y: 15
                    height: 26
                    width: parent.width - 128
                    text: guide.device.online ? guide.device.name + "   /   " + guide.device.link : "Getting started"
                    stamp: true
                    Help { text: modelName.truncated ? modelName.text : "" }
                }
                Ink {
                    anchors.right: parent.right
                    anchors.rightMargin: 24
                    y: 15
                    height: 26
                    display: true
                    text: (guide.position + 1) + " / " + guide.chapters.length
                }
                Ink {
                    id: title
                    objectName: "guideTitle"
                    x: 24
                    width: parent.width - 48
                    y: 44
                    height: 46
                    font.pixelSize: screenWell.width > 640 ? 25 : 22
                    font.weight: Font.Black
                    text: guide.entry[1]
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Rectangle { x: 24; y: 98; width: parent.width - 48; height: 1; color: "#405056" }
                Column {
                    x: 24
                    y: 116
                    width: parent.width - 48
                    spacing: screenWell.height > 500 ? 22 : 14
                    Repeater {
                        model: 3
                        Item {
                            id: step
                            required property int index
                            width: parent.width
                            height: Math.max(line.implicitHeight, 28)
                            Ink {
                                text: "0" + (step.index + 1)
                                display: true
                                font.pixelSize: 16
                            }
                            Ink {
                                id: line
                                objectName: "guideStep_" + step.index
                                x: 40
                                width: parent.width - x
                                text: guide.entry[step.index + 3]
                                wrapMode: Text.WordWrap
                                font.pixelSize: screenWell.width > 640 ? 18 : 16
                                color: "#e3e7e3"
                            }
                        }
                    }
                }
                Ink {
                    id: note
                    objectName: "guideStatus"
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 18
                    height: 52
                    x: 24
                    width: destination.x - x - 10
                    wrapMode: Text.WordWrap
                    font.pixelSize: 14
                    color: guide.unsaved || guide.blocked ? "#ffb17b" : "#b5c5c9"
                    text: guide.unsaved ? "Could not save guide progress. Check profile storage." :
                          guide.blocked || (guide.session.host.demo ? "Sample mode  ·  Preview only" :
                          !guide.device.online ? "No active device" :
                          "Editing   " + guide.session.profile.title + "\nActive    " + guide.session.host.active)
                    Help { text: note.truncated ? note.text : "" }
                }
                Cap {
                    id: destination
                    objectName: "guideVisit"
                    anchors.right: parent.right
                    anchors.rightMargin: 22
                    anchors.verticalCenter: note.verticalCenter
                    width: 184
                    text: guide.entry[2]
                    enabled: !guide.blocked
                    ivory: true
                    hint: guide.blocked || "Show these controls in Crosspoint. Leave the guide open."
                    onClicked: if (!guide.blocked) guide.visit(guide.topic)
                }
            }
            Cap {
                anchors.bottom: parent.bottom
                objectName: "guideSkip"
                width: 132
                text: guide.finished ? "Replay" : "Skip guide"
                hint: guide.finished ? "Start again from the first topic for this model." :
                    "Mark this guide as seen. Use the ? button in the editor to return."
                onClicked: guide.finished ? guide.select(0, true) : guide.complete()
            }
            Row {
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                spacing: 8
                Cap {
                    objectName: "guideBack"
                    width: 106
                    text: "Back"
                    enabled: guide.position > 0
                    hint: enabled ? "Previous topic · Left arrow" : "This is the first topic."
                    onClicked: guide.select(guide.position - 1)
                }
                Cap {
                    objectName: "guideNext"
                    width: 112
                    text: guide.last ? "Finish" : "Next"
                    hint: guide.last ? "Mark this guide as seen and close it." : "Next topic · Right arrow"
                    onClicked: guide.last ? guide.complete() : guide.select(guide.position + 1)
                }
            }
        }
    }
}

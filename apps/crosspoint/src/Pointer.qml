pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: panel
    required property Session session
    signal enableMouse(Item requester)
    signal actions(string key)
    signal dpiSets()
    signal editStages()
    signal testDpi()
    readonly property var output: session.host.output
    readonly property string activeName: session.host.active
    readonly property bool activeProfile: session.profile.title === activeName
    readonly property bool activeDpi: activeProfile || !!session.lockOwner("dpi")
    readonly property bool activeButtons: activeProfile || !!session.lockOwner("g6")
    readonly property bool activeRate: activeProfile || !!session.lockOwner("rate")
    readonly property bool waiting: !!output[unit + "/waitingForMouse"]
    readonly property bool busy: !!output[unit + "/busy"]
    readonly property bool currentReport: session.host.connected && session.currentOutput && session.selectedDevice.online
        && !session.selectedDevice.provisional && !session.selectedDevice.unconfirmed
    readonly property bool available: currentReport && session.live && !busy && !waiting && !output[unit + "/error"]
    readonly property bool software: available && !!output[unit + "/software"]
    readonly property int softwareRevision: output[unit + "/mouseReview"] ?? 0
    readonly property string softwareBlock: session.host.demo ? "The sample mouse previews changes in this window."
        : session.permissionBlock || (!session.saved || session.host.saveFailed ? "Save the profile first."
        : waiting || !session.selectedDevice.online ? "Wake or reconnect the mouse first."
        : !session.selectedDevice.identified ? "Wait for the mouse to be identified."
        : !currentReport || busy ? "Wait for the mouse and active profile to be confirmed."
        : !activeButtons && !activeRate && !session.defaults ? "Switch to this profile to use its buttons and rate."
        : !session.live ? "Apply DPI first. The rate stays saved in this profile."
        : !available ? "Resolve the mouse status before starting software control."
        : software ? "Software control is already on."
        : !softwareRevision ? "Waiting for the tray to confirm DPI on this mouse." : "")
    function softwareTarget() {
        // Compare the edited values and actual panel owners, including when
        // Defaults is selected. Charge reports replace the entire device row.
        if (softwareBlock || assigning)
            return "";
        const device = session.selectedDevice;
        return JSON.stringify([unit, device.instance, endpoint, device.link, softwareRevision,
            activeName, output.outputProfile, session.current, session.profile.title,
            session.locks[unit + "/buttons"], session.locks[unit + "/rate"], rate,
            session.fieldsFor("buttons").map(key => session.edits[key])]);
    }
    readonly property var supportedRates: software && activeRate ? output[unit + "/supportedRates"] ?? [] : []
    // The selected stage, temporary test and device readback can all differ.
    // Use the same current-profile checks as the navigation indicators.
    readonly property int appliedRate: available && (session.marks("dpi/rate") & 1) ? output[unit + "/appliedRate"] ?? 0 : 0
    readonly property int appliedDpi: available && (session.marks("dpi/dpi") & 1) ? output[unit + "/appliedDpi"] ?? 0 : 0
    readonly property bool showingLive: activeDpi && appliedDpi > 0
    readonly property int actualStage: showingLive && software ? output[unit + "/stage"] ?? 0 : 0
    readonly property int limit: 5
    readonly property var table: session.edits.dpi
    readonly property var stages: table.levels
    readonly property int shift: table.shiftDpi
    property int temporary: 0
    property int pressedShift: 0
    readonly property bool assigning: session.deviceSection === "buttons"
    readonly property int buttonGroup: Math.min(session.mouseBank, buttonBanks.length - 1)
    readonly property bool hasScroll: session.profile.mouseFields.some(k => session.scrollInput(k))
    readonly property var buttonBanks: hasScroll ? ["DPI buttons", "G4 · G5 · G9", "Click · tilt", "Scroll"]
                                                 : ["DPI buttons", "G4 · G5 · G9", "Wheel"]
    readonly property bool scrolling: hasScroll && buttonGroup === 3
    readonly property string actionError: output[unit + "/actionError"] || output[unit + "/textError"]
        || output[unit + "/audioCycleError"] || output[unit + "/shortcutError"] || ""
    readonly property string buttonStatus: {
        if (session.host.demo && !session.host.connected)
            return scrolling ? "Sample wheel · Choose one action per notch." : "Sample mouse · Changes stay in this window.";
        if (waiting || !session.selectedDevice.online)
            return "Wake or reconnect this mouse. Saved assignments stay in the profile.";
        if (!session.host.connected)
            return "Reconnect to the tray to check mouse control.";
        if (busy || !currentReport)
            return "Checking mouse control for " + activeName + "…";
        if (output[unit + "/error"])
            return output[unit + "/status"] || "Mouse control failed. Check the device status.";
        if (actionError)
            return actionError;
        if (!activeButtons && !session.defaults)
            return "Editing " + session.profile.title + " · " + activeName + " is active. Switch profiles to use these assignments.";
        if (!software)
            return (scrolling ? "One action per notch. " : "") + (session.live
                ? "Choose Use buttons and rate on DPI stages to start software control."
                : "Apply DPI, then choose Use buttons and rate on DPI stages.");
        if (!unlocked)
            return "Mouse buttons are paused until Plasma confirms the screen is unlocked.";
        if (!(session.marks("buttons") & 1))
            return output[unit + "/actionStatus"] || "Software control is on. Waiting for the button listener.";
        if (session.defaults)
            return activeName + " uses these defaults unless it has its own assignments or a Buttons lock.";
        return (session.lockOwner("g6") ? "Shared from " + session.lockOwner("g6") : activeName) +
            (scrolling ? " · One action per notch." : " · Buttons active. Pass through keeps the software mapping.");
    }
    onHasScrollChanged: if (!hasScroll && session.mouseBank === 3) session.mouseBank = 2
    readonly property string guideTopic: assigning ? "buttons" : "dpi"
    function openSection(topic) {
        if (topic === "buttons")
            temporary = 0;
        if (topic === "buttons" || topic === "dpi")
            session.deviceSection = topic;
    }
    readonly property int selected: temporary || (stages.includes(actualStage) ? actualStage : table.defaultDpi)
    readonly property int stage: stages.indexOf(selected)
    readonly property bool editorActive: !!Window.window?.active
    readonly property bool unlocked: !!session.host.output.unlocked
    readonly property bool holding: pressedShift !== 0 && hold.pressed && editorActive
    readonly property bool held: holding || (showingLive && software && !temporary && !!output[unit + "/held"])
    readonly property bool preview: rail.dragged || holding || temporary !== 0
    readonly property int shown: holding ? shift : preview ? rail.preview : showingLive ? appliedDpi : rail.preview
    readonly property string speedLabel: rail.dragged ? "EDIT"
        : holding || temporary ? (testing && trial === appliedDpi ? (holding ? "SHIFT" : "TEST") : "PREVIEW")
        : held ? "SHIFT" : showingLive ? "LIVE" : "DEFAULT"
    readonly property int rate: session.edits.rate
    readonly property bool ownDpi: "dpi" in session.local
    readonly property string unit: session.selectedDevice.uid
    readonly property bool testing: showingLive && editorActive && !session.host.demo && (!software || unlocked)
    readonly property int trial: testing ? (holding ? pressedShift : temporary) : 0
    property string testTarget: ""
    function applyTrial() {
        if (testTarget && testTarget !== unit)
            session.host.perform(testTarget, "stage", 0);
        if (trial || testTarget === unit)
            session.host.perform(unit, "stage", trial);
        testTarget = trial ? unit : "";
    }
    readonly property string endpoint: session.selectedDevice.endpoint || ""
    function cancelEdits() {
        temporary = 0;
        pressedShift = 0;
        rail?.cancel();
        if (input?.focus)
            input.focus = false;
    }
    onEndpointChanged: cancelEdits()
    onUnitChanged: cancelEdits()
    onActiveNameChanged: cancelEdits()
    onWaitingChanged: if (waiting) cancelEdits()
    onTestingChanged: cancelEdits()
    onTableChanged: cancelEdits()
    onEditorActiveChanged: if (!editorActive) cancelEdits()
    // Lock can end a trial without a focus change. A DPI-only session
    // starts watching the screen only after the first trial request.
    onUnlockedChanged: if (!unlocked && testTarget) cancelEdits()
    onSelectedChanged: if (input?.focus) input.focus = false
    Connections {
        target: panel.session
        function onCurrentChanged() { panel.cancelEdits(); }
    }
    onTrialChanged: applyTrial()
    Component.onDestruction: if (testTarget) session.host.perform(testTarget, "stage", 0)

    function save(levels, normal, target) {
        if (!levels.includes(normal) || !levels.includes(target))
            return;
        temporary = 0;
        session.change("dpi", {
            levels: levels.slice().sort((a, b) => a - b),
            defaultDpi: normal,
            shiftDpi: target
        });
    }
    function choose(level) {
        temporary = 0;
        if (level !== table.defaultDpi)
            save(stages, level, shift);
        else
            session.applyOutput("dpi");
    }
    function move(oldLevel, level) {
        if (!stages.includes(oldLevel) || level < 100 || level > 25600 || level % 50 || stages.includes(level))
            return;
        const moved = value => value === oldLevel ? level : value;
        save(stages.map(moved), moved(table.defaultDpi), moved(shift));
    }
    function add(level) {
        if (stages.length < limit && !stages.includes(level))
            save(stages.concat([level]), level, shift);
    }
    function remove(level) {
        if (level === shift || stages.length <= 1 || !stages.includes(level))
            return;
        const next = stages.filter(x => x !== level);
        const fallback = next[Math.max(0, stages.indexOf(level) - 1)];
        save(next, table.defaultDpi === level ? fallback : table.defaultDpi, shift);
    }
    function nudge(delta) {
        return rail.nextFree(selected, delta);
    }
    function inherit() {
        session.change("dpi", undefined);
    }
    Well {
        id: plate
        width: Math.round(parent.width * .396)
        height: parent.height
        base: "#131b21"
        Ink {
            x: 18
            y: 18
            text: panel.session.selectedDevice.name + "   /   " + panel.session.selectedDevice.link
            width: parent.width - 104
            stamp: true
        }
        Ink {
            anchors.right: parent.right
            anchors.rightMargin: 18
            y: 15
            display: true
            text: (panel.stage + 1) + " / " + panel.stages.length
        }
        Item {
            y: 42
            width: parent.width
            height: parent.height - 155
            MouseShell {
                anchors.centerIn: parent
                session: panel.session
                held: panel.held
                bank: panel.assigning ? panel.buttonGroup : -1
                scale: Math.min((parent.width - 24) / width, parent.height / height)
            }
        }
        Ink {
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height - 110
            objectName: "actual"
            text: panel.shown + " DPI   /   " + panel.speedLabel
            display: true
            font.pixelSize: 19
            color: panel.held ? "#ffa366" : panel.speedLabel === "LIVE" || panel.speedLabel === "TEST" ? "#94eed8" : "#d2dce0"
            Help {
                text: panel.waiting ? "Wake or reconnect this mouse to check its speed."
                    : panel.appliedDpi ? panel.activeName + " · " + panel.appliedDpi + " DPI on the mouse."
                    : "Profile preview. No current DPI reading."
            }
        }
        Row {
            x: 14
            y: parent.height - 68
            spacing: 6
            Cap {
                objectName: "down"
                hint: panel.testing ? "Try the previous stage on the mouse while this window is active." : "Preview the previous stage without changing the default."
                width: Math.round((plate.width - 40) * .26)
                height: 49
                text: "DPI −"
                enabled: panel.stage > 0 && !panel.held
                onClicked: panel.temporary = panel.stages[panel.stage - 1]
            }
            Cap {
                id: hold
                objectName: "shiftHold"
                hint: panel.testing ? "Hold to try Shift speed on this mouse. Release to return." : "Hold to preview Shift speed on the diagram. Release to return."
                width: Math.floor((plate.width - 40) * .48)
                height: 49
                text: "Hold Shift"
                orange: panel.held
                onPressed: panel.pressedShift = panel.shift
                onReleased: panel.pressedShift = 0
                onCanceled: panel.pressedShift = 0
            }
            Cap {
                objectName: "up"
                hint: panel.testing ? "Try the next stage on the mouse while this window is active." : "Preview the next stage without changing the default."
                width: Math.round((plate.width - 40) * .26)
                height: 49
                text: "DPI +"
                enabled: panel.stage < panel.stages.length - 1 && !panel.held
                onClicked: panel.temporary = panel.stages[panel.stage + 1]
            }
        }
    }
    Item {
        anchors.fill: controls
        visible: panel.assigning
        NavigationKey {
            objectName: "closeAssignments"
            marks: panel.session.marks("dpi")
            width: 126
            height: 36
            text: "‹  DPI stages"
            onClicked: panel.openSection("dpi")
        }
        Ink {
            stamp: true
            anchors.right: parent.right
            y: 9
            text: panel.scrolling ? "Wheel rotation   /   Trial" : "Button assignments"
        }
        Row {
            id: banks
            y: 47
            width: parent.width
            spacing: 6
            Repeater {
                model: panel.buttonBanks
                NavigationKey {
                    required property int index
                    required property string modelData
                    objectName: "mouseBank_" + index
                    marks: panel.session.profile.mouseFields.slice(index * 3, index * 3 + 3)
                        .reduce((bits, field) => bits | panel.session.buttonMarks(field), 0)
                    width: Math.floor((banks.width + banks.spacing) / panel.buttonBanks.length) - banks.spacing
                    height: 36
                    text: modelData
                    size: 14
                    latched: panel.buttonGroup === index
                    hint: ["Beside left click, G8 is toward the cable and G7 toward your palm. G6 is the thumb paddle.",
                           "Above the paddle, G4 is toward your palm and G5 toward the cable. G9 sits behind the wheel lock.",
                           "Middle click and both wheel tilts.",
                           "Assign a single action per notch in each direction, including on G-Shift."][index]
                    onClicked: panel.session.mouseBank = index
                }
            }
        }
        Column {
            width: parent.width
            y: 95 + Math.max(0, (parent.height - 400) * .35)
            spacing: 10
            Repeater {
                model: panel.session.profile.mouseFields.slice(panel.buttonGroup * 3, panel.buttonGroup * 3 + 3)
                Well {
                    id: binding
                    required property string modelData
                    readonly property bool scroll: panel.session.scrollInput(modelData)
                    width: parent.width
                    height: scroll ? 101 : 67
                    base: "#1b242a"
                    Column {
                        x: 16
                        width: 89
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: binding.scroll ? -17 : 0
                        Ink {
                            text: panel.session.buttonName(binding.modelData)
                            font.pixelSize: binding.scroll || binding.modelData.startsWith("tilt") ? 14 : 18
                            display: true
                        }
                        Ink {
                            objectName: "location_" + binding.modelData
                            text: panel.session.profile.mouseLocations[binding.modelData] ?? ""
                            visible: text.length > 0
                            width: parent.width
                            font.pixelSize: 13
                            color: "#bad0d7"
                        }
                    }
                    Choice {
                        x: binding.scroll ? 118 : 110
                        width: parent.width - x - 220
                        height: 44
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: binding.scroll ? -17 : 0
                        objectName: "bind_" + binding.modelData
                        destination: panel.session.settingDestination(binding.modelData)
                        readonly property var value: panel.session.edits[binding.modelData]
                        readonly property var options: Array.from(panel.session.host.quickActions(binding.modelData))
                        readonly property int preset: options.indexOf(value)
                        labels: (preset < 0 ? options.concat(value) : options).map(code => panel.session.actionLabel(code))
                        current: preset < 0 ? labels.length - 1 : preset
                        hint: binding.scroll ? "Pass through keeps normal scrolling. Use Actions for key combinations, mouse actions and G-Shift."
                            : value === "native" ? "Send the mouse’s raw software-mode button. It may differ from the usual click."
                            : binding.modelData === "g9" && value === "off" ? "G9 normally cycles onboard slots. In a game with two enabled profiles, choose Actions → Profile Cycle to switch between them."
                            : value === "off" ? "Suppress this button while software control is active."
                            : value === "shift" ? "Hold this button to use the Shift DPI stage. Release to return."
                            : value === "goToShift" ? "Press once to select the Shift DPI stage until you change speeds."
                            : value === "default" ? "Return to the profile’s default speed."
                            : value === "cycle" ? "Advance one stage. After the fastest speed, return to the slowest."
                            : value === "up" || value === "down" ? "Select the next " + (value === "up" ? "faster" : "slower") + " stage without changing the default."
                            : "Choose a button action or use Actions for more bindings."
                        onChosen: i => {
                            if (i < options.length)
                                panel.session.change(binding.modelData, options[i]);
                            else
                                panel.actions(binding.modelData);
                        }
                    }
                    NavigationKey {
                        objectName: "actions_" + binding.modelData
                        marks: panel.session.buttonMarks(binding.modelData)
                        x: parent.width - 212
                        width: 96
                        height: 44
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: binding.scroll ? -17 : 0
                        text: "Actions…"
                        hint: "Edit the primary and G-Shift actions for " + panel.session.buttonName(binding.modelData, true) + "."
                        onClicked: panel.actions(binding.modelData)
                    }
                    SettingSource {
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: binding.scroll ? -17 : 0
                        width: 94
                        session: panel.session
                        setting: binding.modelData
                    }
                    Ink {
                        visible: binding.scroll
                        x: 16
                        y: 62
                        width: parent.width - 32
                        height: 26
                        color: "#b6ddd6"
                        readonly property string field: "layer:" + binding.modelData
                        text: visible ? "G-Shift   /   " + panel.session.actionLabel(panel.session.edits[field]) +
                                        "   ·   " + panel.session.source(field) : ""
                        Help { text: parent.visible ? panel.session.sourceHint(parent.field) : "" }
                    }
                }
            }
        }
        Ink {
            anchors.bottom: parent.bottom
            width: parent.width
            wrapMode: Text.WordWrap
            font.pixelSize: 15
            objectName: "mouseBindingStatus"
            text: panel.buttonStatus
            maximumLineCount: 2
            color: panel.currentReport && panel.actionError ? "#ffb47f" : "#d2dce0"
            Help { text: parent.truncated ? panel.buttonStatus : "" }
        }
    }
    Item {
        id: controls
        visible: !panel.assigning
        x: plate.width + 24
        width: parent.width - x
        height: Math.min(parent.height, 525)
        anchors.verticalCenter: parent.verticalCenter
        NavigationKey {
            objectName: "assignments"
            marks: panel.session.marks("buttons")
            width: 116
            height: 28
            size: 14
            text: "Buttons…"
            hint: "Set DPI buttons, side buttons, G9, middle click and wheel tilt for this profile." +
                  (panel.hasScroll ? " Scroll up and down are available as a separate trial." : "")
            onClicked: panel.openSection("buttons")
        }
        Cap {
            x: 122
            objectName: "dpiSets"
            width: 105
            height: 28
            size: 14
            text: "DPI sets…"
            hint: "Save or apply the stages, default and Shift speed together."
            onClicked: {
                panel.temporary = 0;
                panel.dpiSets();
            }
        }
        Ink {
            anchors.right: parent.right
            y: 2
            objectName: "dpiRoles"
            text: "◆ Shift " + panel.shift + "  /  Default " + panel.table.defaultDpi
            display: true
            font.pixelSize: 14
        }
        Well {
            id: well
            width: parent.width
            y: 30
            height: Math.min(275, controls.height - 247)
            base: "#1b242a"
            DpiRail {
                id: rail
                x: 8
                width: parent.width - 16
                height: parent.height - 73
                levels: panel.stages
                shift: panel.shift
                destination: JSON.stringify([panel.session.settingDestination("dpi"),
                    panel.activeName, panel.session.selectedDevice.instance, panel.endpoint])
                active: panel.selected
                limit: panel.limit
                onChoose: level => panel.choose(level)
                onMove: (oldLevel, newLevel) => panel.move(oldLevel, newLevel)
                onRemove: level => panel.remove(level)
                onAdd: level => panel.add(level)
            }
            Row {
                x: 13
                y: parent.height - 65
                spacing: 6
                Repeater {
                    model: panel.stages
                    Cap {
                        id: stageKey
                        required property int modelData
                        required property int index
                        objectName: "stage_" + index
                        hint: "Stage " + stageMark.stage + " · " + stageMark.description + ". Set " + modelData + " DPI as the default for this profile."
                        Accessible.description: hint
                        width: Math.floor((well.width - 20) / panel.stages.length) - 6
                        height: 51
                        topPadding: padding + travel + 11
                        DpiIndicator {
                            id: stageMark
                            objectName: "stageIndicator_" + stageKey.index
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 6 + stageKey.travel
                            stage: stageKey.index + 1
                        }
                        text: (modelData === panel.shift ? "◆ " : "") + modelData
                        size: 15
                        latched: panel.selected === modelData
                        onClicked: panel.choose(modelData)
                    }
                }
            }
        }
        Row {
            id: stepper
            y: well.y + well.height + 13
            spacing: 5
            Cap {
                objectName: "decrease"
                hint: "Lower this stage by 50 DPI, skipping occupied values."
                width: 43
                symbol: "−"
                size: 19
                enabled: panel.nudge(-50) >= 100
                onClicked: panel.move(panel.selected, panel.nudge(-50))
            }
            C.TextField {
                id: input
                objectName: "exact"
                Help { text: "Move the selected stage. Press Enter to accept in 50 DPI steps." }
                width: Math.floor(controls.width * .23)
                height: 44
                maximumLength: 5
                selectByMouse: true
                color: "#99ead9"
                horizontalAlignment: TextInput.AlignHCenter
                font.family: "Hack"
                font.pixelSize: 18
                background: Well {
                    base: "#0e1f21"
                    radius: 6
                }
                validator: IntValidator {
                    bottom: 100
                    top: 25600
                }
                onActiveFocusChanged: if (activeFocus)
                    selectAll()
                onAccepted: {
                    const value = Number(text);
                    if (value >= 100 && value <= 25600)
                        panel.move(panel.selected, 50 * Math.round(value / 50));
                    focus = false;
                }
                Keys.onEscapePressed: focus = false
                Binding on text {
                    value: String(panel.selected)
                    when: !input.activeFocus
                    restoreMode: Binding.RestoreNone
                }
            }
            Cap {
                objectName: "increase"
                hint: "Raise this stage by 50 DPI, skipping occupied values."
                width: 43
                symbol: "+"
                size: 19
                enabled: panel.nudge(50) <= 25600
                onClicked: panel.move(panel.selected, panel.nudge(50))
            }
            Cap {
                objectName: "setShift"
                width: Math.round(controls.width * .24)
                text: "Set as Shift"
                hint: "Use this speed for DPI Shift and Go to DPI Shift. The default stays the same."
                enabled: panel.shift !== panel.selected
                onClicked: panel.save(panel.stages, panel.table.defaultDpi, panel.selected)
            }
            Cap {
                objectName: "remove"
                width: Math.floor((controls.width - input.width - 111 - controls.width * .24) / 2)
                text: "Remove"
                enabled: panel.selected !== panel.shift
                hint: enabled ? "Remove the selected stage." : panel.stages.length === 1
                    ? "Add a second speed before removing this one." : "Assign Shift to another stage first."
                onClicked: panel.remove(panel.selected)
            }
            Cap {
                objectName: "inherit"
                hint: panel.session.sourceHint("dpi")
                width: Math.floor((controls.width - input.width - 111 - controls.width * .24) / 2)
                text: panel.session.defaults ? "Reset DPI" : "Inherit"
                enabled: panel.ownDpi
                onClicked: panel.inherit()
            }
        }
        Ink {
            y: stepper.y + 55
            text: "50 DPI steps    /    " + panel.session.source("dpi") + " stages"
            color: "#c2cbce"
            font.pixelSize: 13
        }
        Cap {
            objectName: "testDpi"
            y: stepper.y + 49
            anchors.right: parent.right
            anchors.rightMargin: 128
            width: 107
            height: 30
            size: 14
            text: "Test DPI…"
            hint: "Try the same pointer movements at different speeds. Testing leaves your settings unchanged."
            onClicked: panel.testDpi()
        }
        Cap {
            objectName: "editStages"
            y: stepper.y + 49
            anchors.right: parent.right
            width: 122
            height: 30
            size: 14
            text: "Edit table…"
            hint: "Adjust several speeds and their roles before applying them together."
            onClicked: {
                panel.temporary = 0;
                panel.editStages();
            }
        }
        Item {
            width: parent.width
            height: 91
            anchors.bottom: parent.bottom
            Ink {
                stamp: true
                y: 2
                text: "Report rate"
            }
            Cap {
                objectName: "softwareMouse"
                anchors.horizontalCenter: parent.horizontalCenter
                width: 191
                height: 29
                y: -6
                size: 13
                enabled: panel.software || !panel.softwareBlock
                latched: panel.software
                text: panel.software ? "Stop software control" : "Use buttons and rate"
                hint: panel.software ? "Stop button and rate control. Crosspoint checks the original settings before restoring them."
                    : panel.softwareBlock || "Use button assignments and report rate from " + panel.activeName + " and its locked panels until Stop or Quit."
                onClicked: {
                    panel.temporary = 0;
                    if (panel.software)
                        panel.session.host.perform(panel.unit, "stopMouse");
                    else
                        panel.enableMouse(this);
                }
            }
            SettingSource {
                anchors.right: parent.right
                y: -5
                session: panel.session
                setting: "rate"
            }
            Row {
                y: 31
                spacing: 6
                Repeater {
                    model: [125, 250, 500, 1000]
                    Cap {
                        required property int modelData
                        objectName: "rate_" + modelData
                        enabled: !panel.supportedRates.length || panel.supportedRates.includes(String(modelData))
                        readonly property bool currentRate: panel.activeRate && panel.appliedRate === modelData
                        readonly property bool savedRate: panel.rate === modelData
                        hint: (!enabled ? "Unavailable on this connection. The profile keeps its saved rate."
                              : panel.software && panel.activeRate ? "Apply " + modelData + " Hz to the mouse."
                              : "Save " + modelData + " Hz for this profile. Software control uses the active profile’s rate.")
                            + (panel.appliedRate ? "\nMouse · " + panel.appliedRate + " Hz    /    Profile · " + panel.rate + " Hz" : "")
                        width: Math.floor((controls.width - 18) / 4)
                        height: 56
                        size: 16
                        text: modelData + " Hz" + (currentRate ? "\nLive" : savedRate ? "\nSaved" : "")
                        latched: enabled && savedRate
                        onClicked: panel.session.change("rate", modelData)
                    }
                }
            }
        }
    }
}

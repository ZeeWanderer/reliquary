pragma ComponentBehavior: Bound
import QtQuick
import "Keys.js" as Legends

Item {
    id: keys
    required property Session session
    property bool previewCovered: false
    required property bool selectionEnabled
    signal enableVisualizer()
    signal designs()
    signal animate()
    signal sampler()
    signal gameLighting()
    signal syncLights()
    signal assignments()
    signal gameMode()
    function focusGameMode() {
        if (blocks.visible) blocks.restoreFocus();
    }
    signal functionRow(Item source)
    signal browseCommands()
    readonly property bool editingCommands: commandPane.active
    function refreshCommands() {
        if (editingCommands) commandPane.item.showCategory("");
    }
    function searchCommands() {
        commandPane.item.search();
    }
    function finishCommands() {
        if (!editingCommands) return;
        commandPane.active = false;
        if (commandsKey.visible) commandsKey.restoreFocus();
    }
    signal mix(string field, string color)
    property bool backgroundTarget: false
    readonly property string inspected: session.hover || session.key
    readonly property real rail: Math.max(215, Math.min(286, width * .216))
    readonly property int page: Math.max(0, sectionIds.indexOf(session.deviceSection))
    readonly property var sectionIds: ["groups", "patterns", "typing", "power"]
    readonly property string guideTopic: sectionIds[page]
    function openSection(topic) {
        if (!sectionIds.includes(topic))
            return;
        finishCommands();
        session.deviceSection = topic;
        forceActiveFocus();
    }
    readonly property bool typing: page === 2
    readonly property bool patterns: page === 1
    readonly property bool custom: patterns && session.pattern === "animation"
    readonly property bool screenEffect: patterns && session.pattern === "screen"
    readonly property bool mapped: screenEffect && Object.keys(session.edits.sampler?.keys ?? {}).some(code => !session.resolved.painted["k:" + code])
    readonly property bool canFlash: session.live && session.currentOutput && session.editingLiveLighting && session.canLight
    readonly property string shareBlock: gameActive ? "Game lighting is active. Share a monitor when it ends."
        : session.lightingBlock || (!session.host.output.supportsSampler ? "Restart Crosspoint to enable screen sharing."
        : session.host.output.unlocked === false ? "Unlock Plasma before sharing."
        : !session.live ? "Apply lighting on this keyboard before sharing."
        : !mapped ? "Map a screen region to at least one unpainted key."
        : session.saving ? "Wake the keyboard or end power saving before sharing."
        : session.host.output[uid + "/busy"] ? "Waiting for lighting to finish applying." : "")
    readonly property bool shareButton: screenEffect && !session.host.demo && !session.host.output.screenOwner
    readonly property bool gameActive: session.gameColors
    readonly property bool visual: patterns && session.pattern === "audio"
    readonly property string uid: session.selectedDevice.uid
    readonly property bool granted: !!session.outputRequest.audio || !!session.host.output[uid + "/visualizer"]
    readonly property bool showAudio: patterns && !screenEffect && !session.host.demo && (visual || granted)
    property string barTarget: ""
    readonly property string barColor: session.edits.vizMode === "fixed" ? "vizFixed"
                                       : session.edits.vizMode === "reactive" ? "vizLow" : "vizBase"
    readonly property var barFields: ["vizBase",
        ...(barColor === "vizBase" ? [] : [barColor]),
        ...(session.edits.vizMode === "reactive" ? ["vizHigh"] : []),
        ...(session.edits.vizPeaks ? ["vizPeak"] : [])]
    readonly property bool power: page === 3
    readonly property bool multi: page === 0 && session.selection.length > 1
    readonly property bool mixed: multi && session.selection.some(code => session.keyColor(code) !== session.selected)
    readonly property bool previewing: !!board.previewSelection
    readonly property string selectionDetail: {
        if (previewing)
            return "Color preview";
        if (multi)
            return (mixed ? "Mixed · " : "") + owned.length + " custom";
        if (inspected)
            return session.byKey[inspected]?.join(" · ") ?? session.sourceHint("k:" + inspected);
        return "Ctrl+click for multiple";
    }
    readonly property var targets: session.selection.map(key => "k:" + key)
    readonly property var owned: targets.filter(name => name in session.local)
    readonly property var quick: {
        const codes = session.layout.map(k => k.code);
        const choices = {
            "WASD": ["W","A","S","D"],
            "Arrows": ["LEFT","UP","RIGHT","DOWN"],
            "F-keys": codes.filter(code => /^F[0-9]+$/.test(code)),
            "Modifiers": codes.filter(code => /^(?:[LR](?:CTRL|ALT|SHIFT|GUI)|FN)$/.test(code)),
            "Number row": codes.filter(code => /^[0-9]$/.test(code))
        };
        if (!mixed)
            choices["Same color"] = session.lamps.filter(k => session.keyColor(k.code) === session.selected).map(k => k.code);
        choices["All keys"] = session.lamps.map(k => k.code);
        return choices;
    }
    readonly property string paintOwner: session.lockOwner("baseColor") || session.profile.title
    readonly property string effect: session.edits.typing
    readonly property bool typingOff: typing && effect === "off"
    readonly property bool showColors: !custom && !typingOff
    readonly property var colorTargets: visual ? barFields
        : typing ? [session.typingBackground, session.typingPress]
        : session.pattern === "starlight" ? ["skyColor", "starColor"]
        : patternPanel.secondary ? [session.backgroundField, "patternColor"] : [session.backgroundField]
    readonly property string targetField: visual ? (barFields.includes(barTarget) ? barTarget : barColor)
        : patterns || typing ? colorTargets[backgroundTarget || colorTargets.length === 1 ? 0 : 1]
        : session.colorField
    readonly property string colorValue: page ? session.edits[targetField] : session.selected
    function paint(value) {
        if (page) {
            if (session.change(targetField, value) && typing)
                preview();
        } else {
            session.paint(value);
        }
    }
    function preview(keepFocus = false) {
        if (!keepFocus)
            forceActiveFocus();
        if (!board.strike(session.key))
            board.strike("W");
    }
    Keys.onPressed: event => {
        if (typing && !hex.activeFocus && !event.isAutoRepeat && !(event.modifiers & (Qt.ControlModifier | Qt.MetaModifier | Qt.AltModifier)))
            board.preview(event.key, true);
        event.accepted = false;
    }
    Keys.onReleased: event => {
        if (typing && !event.isAutoRepeat)
            board.preview(event.key, false);
        event.accepted = false;
    }
    onTypingChanged: if (!typing) board.clear()
    onActiveFocusChanged: if (!activeFocus) board.clear()
    Connections {
        target: keys.Window.window
        function onActiveChanged() {
            if (!keys.Window.window?.active)
                board.clear();
        }
    }
    property real wave: -1
    NumberAnimation on wave {
        id: hit
        running: false
        from: 0
        to: 1
        duration: keys.session.host.hitDuration
        onStopped: keys.wave = -1
    }
    Connections {
        target: keys.session
        function onSelectedUidChanged() {
            keys.finishCommands();
            hit.stop();
            board.clear();
        }
        function onCurrentChanged() {
            keys.finishCommands();
            hit.stop();
            board.clear();
        }
    }
    Well {
        id: stage
        width: keys.editingCommands ? commandPane.boardWidth : parent.width - keys.rail - 18
        y: keys.editingCommands ? 47 : 0
        height: parent.height - (keys.editingCommands ? 124 : 117)
        base: "#10161a"
        Board {
            id: board
            commandSelection: keys.editingCommands
            previewSelection: allowSelection && !commandSelection ? targetsPanel.preview : null
            covered: keys.previewCovered
            allowSelection: keys.page === 0 && keys.selectionEnabled && !quickPicker.latched && !paletteChoice.latched
            allowSampling: !commandSelection && keys.selectionEnabled && keys.showColors && !keys.power && !quickPicker.latched && !paletteChoice.latched
            onColorPicked: value => keys.mix(keys.targetField, value)
            mode: keys.power ? "off" : keys.effect
            powerPreview: keys.power ? (keys.session.powerInvalid ? "normal" : saver.preview) : ""
            accent: keys.session.edits[keys.session.typingPress]
            decay: keys.session.edits[keys.session.typingFade]
            session: keys.session
            readonly property int footer: commandSelection ? 0 : 49
            width: Math.floor(Math.min(parent.width - (commandSelection ? 18 : 42),
                                       (parent.height - footer - 64) * 18.4 / 6.35 + 32))
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.round((parent.height - footer - height) / 2)
            brightness: gain.preview
            wave: keys.power ? -1 : keys.wave
        }
        Rectangle {
            visible: !keys.editingCommands
            x: 2
            y: parent.height - 49
            width: parent.width - 4
            height: 47
            color: "#20272c"
            radius: 6
            Rectangle {
                width: parent.width
                height: 1
                color: "#080b0d"
            }
            Ink {
                id: keytitle
                x: 18
                height: parent.height
                width: Math.min(144, implicitWidth)
                display: true
                font.pixelSize: 15
                text: keys.power ? "PREVIEW" : keys.typing ? keys.effect.toUpperCase() : keys.screenEffect ? "PREVIEW" : keys.visual ? "SAMPLE BARS" : keys.patterns ? (keys.session.pattern === "keyboardRipple" ? "RIPPLE" : keys.session.pattern.toUpperCase())
                    : keys.previewing ? board.previewSelection.length + (board.previewSelection.length === 1 ? " KEY" : " KEYS")
                    : keys.multi ? keys.targets.length + " KEYS" : Legends.title(keys.inspected) || "KEY LIGHTING"
            }
            Ink {
                id: detail
                objectName: "keyboardDetail"
                x: keytitle.x + keytitle.width + 16
                height: parent.height
                width: Math.max(0, (assign.visible ? assign.x : sync.visible ? sync.x : clearKeys.x) - x - 10)
                readonly property string message: keys.power ? saver.description : keys.screenEffect ?
                      (!keys.mapped ? "Assign a region to an unpainted key"
                      : keys.session.host.output[keys.uid + "/screenActive"] ? "Sample colors · Monitor shared with keyboard"
                      : keys.session.host.output.screenOwner === keys.uid ? "Sample colors · Waiting for monitor"
                      : keys.session.host.output.screenOwner ? "Sample colors · Another keyboard is sharing"
                      : keys.session.host.demo ? "Sample colors · Painted keys stay fixed"
                      : keys.gameActive ? "Sample colors · Game lighting is active"
                      : !keys.session.host.output.supportsSampler ? "Restart Crosspoint to share a monitor"
                      : !keys.session.live ? "Apply lighting to share a monitor" : "Sample colors · Share a monitor for live colors")
                    : keys.visual ? (keys.session.host.demo ? "Simulated playback" : keys.granted ? "Audio allowed for this keyboard" : "No playback access")
                    : keys.patterns && keys.session.pattern === "keyboardRipple" ? "Preview shows the background" : keys.patterns ? "Painted keys stay fixed" : keys.typing ? (keys.effect === "off" ? "Select Echo or Ripple to try a typing effect" : keys.effect === "echo" ? "Release each key to start its fade" : "The wave starts at the last key pressed")
                    : keys.selectionDetail
                text: {
                    if (keys.page || keys.multi || keys.previewing) return message;
                    if (!keys.inspected) return width < 156 ? "Ctrl+click" : message;
                    if (width >= 350 || keys.session.byKey[keys.inspected]) return message;
                    return keys.session.source("k:" + keys.inspected) + " · " + keys.session.keyColor(keys.inspected).toUpperCase();
                }
                font.pixelSize: 14
                color: "#c7cdcf"
                Help { text: detail.truncated || detail.text !== detail.message ? detail.message : "" }
            }
            NavigationKey {
                id: assign
                objectName: "assignRow"
                marks: keys.session.marks("groups/assignments")
                visible: keys.page === 0
                anchors.right: fn.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 106
                height: 33
                size: 13
                text: "Assignments"
                hint: "Give F1–F12 and G-Shift shortcuts, media actions or mouse clicks."
                onClicked: keys.assignments()
            }
            Cap {
                id: fn
                objectName: "fnRow"
                visible: keys.page === 0
                anchors.right: blocks.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 76
                height: 33
                size: 13
                text: "Fn row"
                hint: "Check or invert F1–F12 on the current host, across profiles."
                onClicked: keys.functionRow(fn)
            }
            NavigationKey {
                id: blocks
                objectName: "gameMode"
                marks: keys.session.marks("groups/gameMode")
                visible: keys.page === 0
                anchors.right: clearKeys.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 110
                height: 33
                size: 13
                text: "Game Mode"
                hint: "Choose keys to block with the keyboard’s physical Game Mode switch."
                orange: !!keys.session.host.output[keys.uid + "/modeError"]
                onClicked: keys.gameMode()
            }
            NavigationKey {
                id: sync
                objectName: "syncLighting"
                marks: keys.session.marks("patterns/syncLighting")
                visible: keys.patterns && (keys.session.lightingPeers.length > 1 || keys.session.local.syncLighting === true)
                anchors.right: clearKeys.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                height: 33
                width: 106
                size: 13
                latched: !!keys.session.local.syncLighting
                text: latched ? "Synced…" : "Sync…"
                readonly property string owner: keys.session.lockOwner("pattern")
                readonly property string blocked: !keys.session.saved ? "Check the profile before changing the group."
                    : owner && owner !== keys.session.profile.title ? "Edit " + owner + " to change its lighting group."
                    : !keys.session.selectedDevice.lightingSyncReady ? "Wake or reconnect this keyboard to sync."
                    : !keys.session.shareable.length ? "Choose Fixed, Off, Breathing, Color cycle, Color wave, Two colors or Scanner."
                    : ""
                enabled: !blocked
                hint: blocked || "Share the background effect across keyboards in this profile. Each keyboard keeps its own live access."
                onClicked: keys.syncLights()
            }
            Cap {
                id: clearKeys
                visible: !keys.typing && !keys.power && !keys.showAudio && !keys.shareButton
                objectName: "clearPaint"
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 132
                height: 33
                size: 13
                readonly property bool selectedKeys: keys.page === 0 && keys.targets.length > 0
                enabled: !selectedKeys && keys.session.painted.length > 0
                text: "Clear all paint"
                hint: !keys.session.painted.length ? "No custom colors here in " + keys.paintOwner + "."
                    : selectedKeys ? "Reset selected colors beside the palette. To clear everything, choose Clear selection in Quick select first."
                    : "Remove this keyboard’s key and group colors from " + keys.paintOwner + ". Undo with Ctrl+Z."
                onClicked: keys.session.clearFields(keys.session.painted)
            }
            Cap {
                visible: keys.shareButton
                objectName: "startSampler"
                anchors.fill: clearKeys
                size: 13
                enabled: !keys.shareBlock
                text: "Share monitor…"
                hint: keys.shareBlock || "Choose one monitor in Plasma. Sharing continues in the tray."
                onClicked: keys.session.host.perform(keys.uid, "startSampler")
            }
            Cap {
                visible: keys.showAudio
                objectName: "audioAccess"
                anchors.fill: clearKeys
                size: 13
                enabled: keys.granted ? keys.session.host.connected : keys.session.canLight
                text: keys.granted ? "Revoke audio" : "Allow audio…"
                hint: !enabled ? keys.session.lightingBlock : keys.granted ? "Stop using playback for this keyboard across all profiles. Keep lighting and typing."
                    : "Let this keyboard use the default audio output across profiles. The preview always uses sample bars."
                onClicked: {
                    if (keys.granted)
                        keys.session.host.keyboardMode(keys.uid, "stopVisualizer");
                    else
                        keys.enableVisualizer();
                }
            }
            Cap {
                visible: keys.power
                objectName: "resetPower"
                anchors.fill: clearKeys
                size: 13
                text: "Reset power"
                enabled: saver.supported && keys.session.host.powerReadable && !!keys.session.savedPower
                hint: !keys.session.host.powerReadable ? saver.description
                    : keys.session.powerInvalid ? "Remove the unreadable power settings for this keyboard only."
                    : "Restore this keyboard’s power settings. Keep its lighting and profile choices."
                onClicked: {
                    if (keys.session.host.setPower(keys.session.selectedDevice.uid, {}))
                        saver.preview = "idle";
                }
            }
            Cap {
                visible: keys.typing
                anchors.fill: clearKeys
                size: 13
                text: "G HUB colors"
                objectName: "echoPair"
                enabled: keys.effect !== "off"
                hint: keys.session.pattern === "starlight" ? "Set a red sky and cyan presses. Keep the stars. Undo both with Ctrl+Z."
                    : keys.session.pattern === "keyboardRipple" ? "Set a red ripple background and cyan presses. Undo both with Ctrl+Z."
                    : "Set a red typing background and cyan presses. Undo both with Ctrl+Z."
                onClicked: {
                    keys.session.applyTypingColors();
                    keys.preview();
                }
            }
        }
    }
    Item {
        id: rack
        visible: !keys.editingCommands
        x: parent.width - width
        width: keys.rail
        height: Math.min(stage.height, 470)
        y: Math.round((stage.height - height) / 2)
        Row {
            spacing: 5
            Repeater {
                model: ["Keys", "Effects", "Typing", "Power"]
                NavigationKey {
                    required property int index
                    required property string modelData
                    objectName: keys.sectionIds[index]
                    marks: keys.session.marks(objectName)
                    width: Math.floor((rack.width - 15) / 4)
                    size: rack.width < 236 ? 12 : 13
                    height: 41
                    hint: index === 3 ? "Inactivity and battery settings for this keyboard in every profile." : text
                    latched: keys.page === index
                    text: modelData
                    onClicked: keys.openSection(objectName)
                }
            }
        }
        KeyboardPower {
            id: saver
            session: keys.session
            visible: keys.power
            y: 48
            width: parent.width
            height: parent.height - y
            footer: powerFooter
            onMix: color => keys.mix("idleColor", color)
        }
        Patterns {
            id: patternPanel
            onAnimate: keys.animate()
            onSampler: keys.sampler()
            session: keys.session
            y: 48
            width: parent.width
            height: parent.height - y
            visible: keys.patterns
        }
        Typing {
            y: 48
            width: parent.width
            height: parent.height - 48
            visible: keys.typing
            session: keys.session
            onPreview: keepFocus => keys.preview(keepFocus)
        }
        NavigationKey {
            anchors.bottom: parent.bottom
            anchors.right: parent.right
            width: 63
            height: 46
            text: "Games"
            size: 13
            visible: keys.page === 0
            objectName: "gameLighting"
            marks: keys.session.marks("groups/gameLighting")
            hint: "Connect a game and preview how its events light the keyboard."
            onClicked: keys.gameLighting()
        }
        Cap {
            anchors.bottom: parent.bottom
            width: parent.width - 70
            height: 46
            size: 13
            objectName: "hit"
            enabled: keys.session.lit
            visible: keys.page === 0
            text: "Simulate damage"
            orange: hit.running
            hint: !enabled ? "Enable lighting and raise the brightness first."
                    : keys.canFlash ? "Flash this keyboard red, then return to the active profile."
                    : "Preview a red wave. " + (keys.session.lightingBlock || "Apply lighting to flash this keyboard too.")
            onClicked: {
                hit.restart();
                if (keys.canFlash)
                    keys.session.host.perform(keys.uid, "damage");
            }
        }
        KeyColors {
            id: targetsPanel
            session: keys.session
            y: 48
            visible: keys.page === 0
            width: parent.width
            height: parent.height - 107
        }
    }
    Loader {
        id: commandPane
        active: false
        anchors.fill: parent
        readonly property int boardWidth: width - Math.min(640, Math.round(width * .46)) - 18
        sourceComponent: Commands {
            session: keys.session
            boardWidth: commandPane.boardWidth
            onDone: keys.finishCommands()
            onBrowse: keys.browseCommands()
            onMix: (field, color) => keys.mix(field, color)
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: keys.visible && keys.selectionEnabled && (board.selectingRange || commandPane.active)
        autoRepeat: false
        onActivated: {
            if (board.selectingRange) board.cancelRange();
            else keys.finishCommands();
        }
    }
    Trim {
        visible: !keys.editingCommands
        y: keys.height - 99
    }
    Item {
        id: powerFooter
        y: parent.height - 83
        width: parent.width
        height: 83
        visible: keys.power
    }
    Item {
        visible: !keys.power && !keys.editingCommands
        y: parent.height - 83
        width: parent.width
        height: 83
        Ink {
            x: 1
            stamp: true
            width: 145
            visible: keys.page === 0 && !keys.session.game
            text: keys.multi ? keys.targets.length + " keys" : Legends.title(keys.session.label)
        }
        NavigationKey {
            y: -10
            width: 136
            height: 31
            size: 13
            visible: keys.page === 0 && keys.session.game
            id: commandsKey
            text: "Commands"
            objectName: "commands"
            marks: keys.session.marks("groups/commands")
            hint: "Find the keys for a game command or name the selected keys."
            onClicked: commandPane.active = true
        }
        Choice {
            id: quickPicker
            x: 146
            y: -10
            width: 122
            height: 31
            visible: keys.page === 0
            objectName: "quick"
            labels: ["Clear selection", ...Object.keys(keys.quick)]
            text: "Quick select  ▾"
            current: keys.session.key || keys.session.group >= 0 ? -1 : 0
            hint: "Select a group of keys to paint or clear together."
            onChosen: index => keys.session.selectKeys(keys.quick[labels[index]] ?? [])
        }
        Row {
            y: -10
            visible: keys.page > 0 && keys.showColors
            spacing: 5
            Repeater {
                model: keys.colorTargets
                NavigationKey {
                    required property string modelData
                    required property int index
                    objectName: "target_" + modelData
                    marks: keys.visual ? keys.session.settingMarks(modelData) : -1
                    text: keys.visual ? ({vizFixed: "Bars", vizLow: "Low", vizHigh: "High", vizPeak: "Peak", vizBase: "Base"})[modelData] ?? ""
                          : modelData === "skyColor" ? "Sky" : modelData === "starColor" ? "Stars"
                          : index ? (keys.typing ? "Press" : "Accent") : "Background"
                    leftPadding: 21
                    width: keys.visual ? 81 : index ? 90 : 126
                    height: 31
                    size: 13
                    latched: modelData === keys.targetField
                    onClicked: {
                        if (keys.visual)
                            keys.barTarget = modelData;
                        else
                            keys.backgroundTarget = index === 0;
                    }
                    hint: keys.visual ? keys.session.title(modelData)
                        : modelData === "skyColor" ? "Color behind the stars. Keeps the background of other effects."
                        : modelData === "starColor" ? "Brightest color of each star. Painted keys stay fixed."
                        : index ? (keys.typing ? "Color when a key is pressed." : "Secondary effect color.") : "Color between presses. Explicit key and group colors take priority."
                    Rectangle {
                        x: 9
                        y: 7 + parent.travel
                        width: 14
                        height: 14
                        radius: 3
                        color: keys.session.edits[parent.modelData]
                        border.color: "#8610171a"
                    }
                }
            }
        }
        Cap {
            x: 277
            y: -10
            width: Math.min(118, mixColor.x - x - 8)
            height: 31
            size: 13
            visible: keys.page === 0
            text: "Key sets…"
            objectName: "keySets"
            hint: "Save or reuse this profile’s key and group highlights."
            onClicked: keys.designs()
        }
        Cap {
            visible: keys.patterns && patternPanel.timed
            objectName: "animateTimed"
            x: 226
            y: -10
            width: 128
            height: 31
            size: 13
            text: "Animations…"
            hint: "Create a keyboard animation or load a saved one."
            onClicked: keys.animate()
        }
        Ink {
            visible: !keys.showColors
            width: stage.width
            height: 68
            wrapMode: Text.WordWrap
            color: "#c4d0d6"
            text: keys.typingOff ? "Echo and Ripple keep their own colors and timing. Select one to edit it."
                                 : "Edit animation changes the background. Keys and groups with their own colors stay fixed during playback."
        }
        Cap {
            id: mixColor
            visible: keys.showColors
            objectName: "mixColor"
            anchors.right: hex.left
            anchors.rightMargin: 8
            y: -10
            width: 96
            height: 31
            size: 13
            text: "Mix RGB"
            hint: "Mix a color or Alt+click a key to sample it for this target."
            onClicked: keys.mix(keys.targetField, keys.colorValue)

        }
        HexField {
            id: hex
            visible: keys.showColors
            objectName: "hex"
            anchors.right: colors.right
            y: -5
            width: 92
            height: 25
            value: keys.mixed ? "" : keys.colorValue
            placeholderText: keys.mixed ? "Mixed" : "Hex"
            placeholderTextColor: "#aec3c8"
            onEntered: hex => keys.paint(hex)
        }
        Row {
            id: colors
            visible: keys.showColors
            y: 26
            spacing: 4
            Choice {
                id: paletteChoice
                objectName: "palette"
                width: 110
                height: 48
                labels: Object.keys(keys.session.palettes)
                current: labels.indexOf(keys.session.host.paletteName)
                enabled: !keys.session.paletteBlock
                onChosen: index => keys.session.host.paletteName = labels[index]
                hint: keys.session.paletteBlock || "Choose a palette across profiles. This keeps the current lighting."
            }
            Repeater {
                model: keys.session.palette.concat(["#000000"])
                delegate: Cap {
                    id: swatch
                    required property int index
                    required property string modelData
                    objectName: "paint_" + index
                    width: Math.floor((stage.width - 110 - 98 - 50) / (keys.session.palette.length + 1))
                    height: 48
                    latched: !keys.mixed && keys.colorValue === modelData
                    ivory: false
                    hint: "Set " + (keys.page ? keys.session.title(keys.targetField) : keys.multi ? "selection" : keys.session.label) + " to " + (modelData === "#000000" ? "off" : modelData)
                    onClicked: keys.paint(modelData)
                    Accessible.name: modelData === "#000000" ? "Off" : modelData
                    contentItem: Rectangle {
                        color: swatch.modelData
                        radius: 4
                        border.color: swatch.latched ? "#ffffff" : "#111519"
                        border.width: swatch.latched ? 2 : 1
                        Rectangle {
                            x: 3
                            y: 2
                            width: parent.width - 6
                            height: 3
                            radius: 1
                            color: "#47ffffff"
                        }
                        Ink {
                            anchors.centerIn: parent
                            text: swatch.modelData === "#000000" ? "Off" : swatch.latched ? "✓" : ""
                            color: swatch.modelData === "#000000" ? "#ddd" : "#14191c"
                            font.weight: Font.Black
                            font.pixelSize: swatch.modelData === "#000000" ? 12 : 18
                        }
                    }
                }
            }
        }
        SettingSource {
            x: stage.width - width
            y: 26
            height: 48
            width: 98
            session: keys.session
            visible: !keys.multi && keys.showColors
            setting: keys.targetField
        }
        Cap {
            objectName: "clearSelectedPaint"
            x: stage.width - width
            y: 26
            height: 48
            width: 98
            visible: keys.multi
            enabled: keys.owned.length > 0
            size: 13
            text: enabled ? "Clear " + keys.owned.length + " ↶" : keys.session.defaults ? "Built-in" : "Inherited"
            ink: enabled ? "#ffc38f" : "#bcc9d1"
            plastic: enabled ? "#353e46" : "#242c32"
            hint: enabled ? "Remove selected key colors from " + keys.paintOwner + ". Undo with Ctrl+Z."
                          : "All selected keys follow their underlying colors."
            onClicked: keys.session.clearFields(keys.owned)
        }
        Ink {
            x: rack.x
            stamp: true
            text: rack.width < 240 ? "Light" : "Brightness"
        }
        Ink {
            id: gainLabel
            anchors.right: parent.right
            display: true
            text: Math.round(gain.preview) + "%"
            font.pixelSize: 14
        }
        SettingSource {
            anchors.right: parent.right
            anchors.rightMargin: 47
            y: -7
            session: keys.session
            setting: "brightness"
        }
        Fader {
            id: gain
            valueLabel: gainLabel
            objectName: "brightness"
            x: rack.x
            y: 28
            width: rack.width
            destination: keys.session.settingDestination("brightness")
            acceptedValue: keys.session.intensity
            Accessible.name: "Brightness"
            onCommit: level => keys.session.change("brightness", level)
        }
    }
}

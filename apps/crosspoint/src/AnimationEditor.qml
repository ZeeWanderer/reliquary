pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

LightingWindow {
    id: panel
    objectName: "animationWindow"
    field: "pattern"
    label: "Animation"
    readonly property bool suspended: designs.showing || mixer.showing
    readonly property bool inlineSaveRecovery: mixer.showing || designs.showing
    helpScope: mixer.showing ? (mixer.item as ColorMixer).contentItem : designs.showing ? (designs.item as Presets).contentItem : null
    PopupLoader {
        id: designs
        parent: panel.workArea
        sourceComponent: Presets {
            session: panel.session
            animationDraft: panel.draft
            anchorX: (panel.width - width) / 2
            y: (panel.height - height) / 2
            onLoadedAnimation: draft => panel.loadDraft(draft)
            onSavedAnimation: panel.rememberSaved()
        }
    }
    PopupLoader {
        id: mixer
        parent: panel.workArea
        sourceComponent: ColorMixer {
            sourceFrame: panel.current
            session: panel.session
            anchorX: (panel.width - width) / 2
            y: (panel.height - height) / 2
            onBrushColor: color => panel.setBrush(color)
        }
    }
    readonly property var directions: ["cycle", "reverse", "bounce", "random"]
    readonly property var curves: ["linear", "inOutQuad", "outInQuad", "inOutCubic", "outCirc", "inCirc", "outInCubic", "inOutCirc", "outInBack", "hold"]
    readonly property var curveNames: ["Linear", "Ease in/out · Quad", "Ease out/in · Quad", "Ease in/out · Cubic", "Ease out · Circular", "Ease in · Circular", "Ease out/in · Cubic", "Ease in/out · Circular", "Ease out/in · Back", "Hold"]
    property var draft: fresh()
    property var saved: draft
    property var undo: []
    property var redo: []
    property var copied: null
    property int index: 0
    readonly property var frames: draft.frames
    readonly property var current: frames[shown] ?? frames[0]
    dirty: visible && !host.sameObject(saved, draft)
    readonly property bool ready: visible && !suspended && !pending
    readonly property bool editing: ready && !playing
    readonly property string editHint: playing ? "Stop playback to edit frames." : ""
    readonly property bool menuOpen: direction.latched || curve.latched
    readonly property bool shortcuts: ready && !menuOpen && !speed.pressed && !stroke && !timeline.dragging
    readonly property bool deviceReady: !retired && session.canLight && session.live &&
        !!host.output.unlocked && !!host.output[session.unit + "/animationOffer"]
    readonly property string destination: deviceReady ? "Screen + keyboard" : "Screen only"
    readonly property string playbackStatus: {
        if (host.animationRoute === "playing")
            return "Screen + keyboard   /   Stop to resume the active profile.";
        if (host.animationRoute === "pending")
            return "Playing on screen   /   Waiting for the keyboard…";
        if (host.animationRoute === "interrupted")
            return "Screen only   /   Keyboard preview ended. Stop and play again to retry.";
        if (host.demo) return "Screen only   /   Sample keyboard.";
        if (session.gameColors) return "Screen only   /   Game lighting is active.";
        if (host.output.screenOwner === session.unit) return "Screen only   /   Screen sampler is active.";
        return "Screen only   /   " + (session.lightingBlock || (!session.live
            ? "Apply lighting to preview on this keyboard." : "Keyboard preview unavailable."));
    }
    readonly property bool canAdd: frames.length < 256
    property string brush: "#ffffff"
    property var selection: []
    property bool selecting: false
    property bool erase: false
    property var stroke: null
    property var visited: []
    property bool playing: false
    property var sample: ({})
    readonly property int shown: playing ? (sample.index ?? index) : index
    readonly property var colors: {
        if (playing && sample.colors)
            return sample.colors;
        const paint = stroke ?? current.keys, result = {};
        for (const key of session.lamps)
            result[key.code] = paint[key.code] ?? current.color;
        return result;
    }

    function blank(color = "#00ffff") {
        return {color: color, length: 5, curve: "linear", keys: {}};
    }
    function fresh() {
        return {type: "animation", speed: 200, direction: "cycle", frames: [blank(), blank("#ff0000")]};
    }
    function snapshot() { return {data: draft, index: index}; }
    function restore(entry) {
        stop();
        selection = [];
        stroke = null;
        issue = "";
        index = entry.index;
        draft = entry.data;
        timeline.reveal();
    }
    function commit(next, slot = index) {
        if (host.sameObject(next, draft)) {
            // A move across identical frames changes only the cursor.
            if (slot !== index)
                select(slot);
            return;
        }
        undo = undo.slice(-31).concat(snapshot());
        redo = [];
        restore({data: next, index: slot});
    }
    function history(forward) {
        const entries = forward ? redo : undo;
        if (!entries.length)
            return;
        const before = snapshot();
        restore(entries[entries.length - 1]);
        if (forward) {
            undo = undo.concat(before);
            redo = redo.slice(0, -1);
        } else {
            redo = redo.concat(before);
            undo = undo.slice(0, -1);
        }
    }
    function update(fields) { commit(Object.assign({}, draft, fields)); }
    function patch(fields, slot = index) {
        const next = frames.slice();
        next[slot] = Object.assign({}, next[slot], fields);
        commit(Object.assign({}, draft, {frames: next}), slot);
    }
    function resizeFrame(slot, ticks) {
        patch({length: Math.max(1, Math.min(1000, Math.round(ticks)))}, slot);
    }
    function select(n) {
        stop();
        selection = [];
        index = Math.max(0, Math.min(n, frames.length - 1));
        timeline.reveal();
    }
    function insert(frame, slot = index + 1) {
        if (!canAdd || !frame)
            return;
        const next = frames.slice();
        next.splice(slot, 0, frame);
        commit(Object.assign({}, draft, {frames: next}), slot);
    }
    function remove() {
        if (frames.length <= 2)
            return;
        const next = frames.slice();
        next.splice(index, 1);
        commit(Object.assign({}, draft, {frames: next}), Math.min(index, next.length - 1));
    }
    function move(from, to) {
        if (to === from || to < 0 || to >= frames.length)
            return;
        const next = frames.slice();
        next.splice(to, 0, next.splice(from, 1)[0]);
        commit(Object.assign({}, draft, {frames: next}), to);
    }
    function beginStroke(right, extend) {
        erase = right;
        visited = [];
        if (selecting && !extend && !right)
            selection = [];
        if (!selecting || erase)
            stroke = Object.assign({}, current.keys);
    }
    function touchKey(key) {
        if (visited.includes(key))
            return;
        visited = visited.concat(key);
        if (selecting && !erase) {
            selection = selection.includes(key) ? selection.filter(c => c !== key) : selection.concat(key);
        } else {
            const next = Object.assign({}, stroke);
            if (erase || brush === current.color)
                delete next[key];
            else
                next[key] = brush;
            stroke = next;
        }
    }
    function endStroke() {
        if (stroke) {
            patch({keys: stroke});
            stroke = null;
        }
        visited = [];
    }
    function setBrush(color) {
        brush = color;
        if (selection.length) {
            const next = Object.assign({}, current.keys);
            for (const key of selection) {
                if (color === current.color) delete next[key];
                else next[key] = color;
            }
            patch({keys: next});
        }
    }
    function stop() {
        if (playing) {
            const n = shown;
            playing = false;
            index = n;
            sample = {};
            host.stopDraft();
        }
    }
    function play() {
        if (playing) {
            stop();
            return;
        }
        if (!host.prepareDraft(draft, session.resolved, index, deviceReady ? session.unit : "")) {
            issue = "Cannot preview this animation. Check the frame colors and timing.";
            return;
        }
        issue = "";
        selection = [];
        playing = true;
    }
    function loadDraft(data) {
        commit(data, 0);
        rememberSaved();
    }
    function rememberSaved() { saved = draft; }
    onBeforeReview: {
        if (designs.showing) (designs.item as Presets).close();
        if (mixer.showing) (mixer.item as ColorMixer).close();
        stop();
    }
    function apply() {
        stop();
        if (!applyField(draft)) return;
        rememberSaved();
        leave("apply");
    }
    onStartDraft: {
        host.perform(session.unit, "animationEditor", 1);
        pending = "";
        selecting = false;
        copied = null;
        undo = [];
        redo = [];
        const custom = session.pattern === "animation";
        const valid = custom && host.validAnimation(session.edits.pattern ?? {});
        restore({data: valid ? session.edits.pattern : fresh(), index: 0});
        if (custom && !valid)
            issue = "This animation is invalid. Apply a new one to replace it, or cancel to keep the original.";
        rememberSaved();
    }
    onReleaseDraft: {
        stop();
        host.perform(session.unit, "animationEditor", 0);
        stroke = null;
        undo = [];
        redo = [];
        copied = null;
        draft = fresh();
        saved = draft;
    }
    onVisibilityChanged: if (panel.visibility === Window.Minimized) panel.stop()
    PreviewClock {
        active: panel.playing && panel.ready && !!board.Window.window?.visible
                && board.Window.window?.visibility !== Window.Minimized
        sample: function() {
            panel.sample = panel.host.sampleDraft();
            return panel.sample.delay ?? 0;
        }
    }
    Shortcut {
        enabled: panel.visible && !panel.suspended && !panel.menuOpen
        sequence: "Escape"
        onActivated: {
            if (timeline.dragging) timeline.cancelDrag();
            else if (panel.playing) panel.stop();
            else if (panel.pending) panel.pending = "";
            else panel.ask("cancel");
        }
    }
    Shortcut { enabled: panel.shortcuts; sequence: "Ctrl+Z"; onActivated: panel.history(false) }
    Shortcut { enabled: panel.shortcuts; sequence: "Ctrl+Shift+Z"; onActivated: panel.history(true) }
    Shortcut { enabled: panel.shortcuts && !panel.playing; sequence: "Ctrl+C"; onActivated: panel.copied = panel.current }
    Shortcut { enabled: panel.shortcuts && !panel.playing; sequence: "Ctrl+V"; onActivated: panel.insert(panel.copied) }
    Shortcut {
        enabled: panel.shortcuts && !panel.playing && panel.frames.length > 2
        sequences: ["Delete", "Backspace"]
        autoRepeat: false
        onActivated: panel.remove()
    }
    Shortcut { enabled: panel.shortcuts && !speed.activeFocus; sequence: "Left"; onActivated: panel.select(panel.shown - 1) }
    Shortcut { enabled: panel.shortcuts && !speed.activeFocus; sequence: "Right"; onActivated: panel.select(panel.shown + 1) }
    Shortcut { enabled: panel.shortcuts && !speed.activeFocus; sequence: "Home"; onActivated: panel.select(0) }
    Shortcut { enabled: panel.shortcuts && !speed.activeFocus; sequence: "End"; onActivated: panel.select(panel.frames.length - 1) }
    Shortcut { enabled: panel.shortcuts; sequence: "Space"; onActivated: panel.play() }

    Item {
        parent: panel.workArea
        anchors.fill: parent
        Item {
            anchors.fill: parent
            enabled: !panel.pending
            Ink {
                width: parent.width - 622
                height: 37
                font.pixelSize: 16
                text: (panel.dirty ? "● " : "") + (panel.session.lockOwner(panel.field) ? "Locked to " : "Profile  /  ") + panel.owner
                color: "#a7eee2"
                Help { text: panel.owner + "\n" + panel.session.sourceHint(panel.field) }
            }
            Row {
                anchors.right: parent.right
                spacing: 6
                Cap {
                    objectName: "newAnimation"
                    text: "New"
                    width: 80
                    height: 37
                    hint: "Start with two frames. Undo to recover the previous draft."
                    onClicked: panel.commit(panel.fresh(), 0)
                }
                Cap {
                    objectName: "animationLibrary"
                    text: "Animations…"
                    width: 147
                    height: 37
                    hint: "Save this draft or load a copy of a built-in or saved animation."
                    onClicked: { panel.stop(); (designs.get() as Presets).open(); }
                }
                Cap {
                    objectName: "draftUndo"
                    text: "Undo"
                    width: 78
                    height: 37
                    enabled: panel.undo.length > 0
                    hint: "Undo the last draft edit (Ctrl+Z)."
                    onClicked: panel.history(false)
                }
                Cap {
                    objectName: "draftRedo"
                    text: "Redo"
                    enabled: panel.redo.length > 0
                    width: 78
                    height: 37
                    hint: "Redo a draft edit (Ctrl+Shift+Z)."
                    onClicked: panel.history(true)
                }
                Cap {
                    text: "Cancel"
                    objectName: "cancelAnimation"
                    width: 94
                    height: 37
                    onClicked: panel.ask("cancel")
                }
                Cap {
                    objectName: "applyAnimation"
                    text: "Apply"
                    width: 104
                    height: 37
                    enabled: panel.session.saved && !panel.session.equal(panel.session.edits.pattern, panel.draft)
                    ivory: enabled
                    hint: "Set this profile’s animation. Existing key and group paint stays fixed."
                    onClicked: panel.apply()
                }
            }
            Well {
                id: canvas
                width: parent.width - playback.width - 12
                y: 48
                height: parent.height - 262
                base: "#10161a"
                Board {
                    id: board
                    anchors.centerIn: parent
                    width: Math.max(240, Math.min(parent.width - 24, (parent.height - 68) * 18.4 / 6.35 + 32))
                    session: panel.session
                    brightness: panel.playing ? panel.session.intensity : 100
                    wave: -1
                    mode: "off"
                    accent: "#ffffff"
                    decay: 0
                    draftEditor: panel
                    gameColors: panel.colors
                    allowSampling: panel.editing
                    onColorPicked: value => {
                        if (panel.selecting)
                            (mixer.get() as ColorMixer).edit("frameBrush", value);
                        else
                            panel.brush = value;
                    }
                }
            }
            Well {
                id: playback
                anchors.right: parent.right
                y: canvas.y
                width: Math.max(296, Math.min(360, Math.round(parent.width * .3)))
                height: canvas.height
                readonly property real gap: Math.max(0, (height - 272) / 6)
                base: "#1a2329"
                Ink {
                    x: 14
                    y: 10 + Math.round(playback.gap)
                    stamp: true
                    text: "Playback"
                }
                Ink {
                    objectName: "animationDestination"
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    y: 8 + Math.round(playback.gap)
                    font.pixelSize: 13
                    color: panel.playing && panel.host.animationRoute === "playing" ? "#a7eee2" : "#ced7dc"
                    text: !panel.playing ? panel.destination
                        : panel.host.animationRoute === "pending" ? "Connecting…"
                        : panel.host.animationRoute === "playing" ? "Screen + keyboard" : "Screen only"
                    Help { text: panel.playing ? panel.playbackStatus : panel.deviceReady
                        ? "Play temporarily on this keyboard. Other linked keyboards keep their current effect."
                        : panel.playbackStatus }
                }
                Choice {
                    id: direction
                    objectName: "frameDirection"
                    enabled: !panel.playing
                    hint: panel.editHint || "Choose the order in which frames play."
                    x: 12
                    y: 29 + Math.round(playback.gap)
                    width: parent.width - 24
                    height: 37
                    labels: ["Cycle", "Reverse", "Bounce", "Random"]
                    current: panel.directions.indexOf(panel.draft.direction)
                    onChosen: i => panel.update({direction: panel.directions[i]})
                }
                Ink { x: 14; y: 76 + Math.round(playback.gap * 2); stamp: true; text: "Time per tick" }
                Ink {
                    id: tickLabel
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    y: 73 + Math.round(playback.gap * 2)
                    display: true
                    text: Math.round(speed.preview) + " ms"
                }
                Fader {
                    id: speed
                    valueLabel: tickLabel
                    objectName: "frameSpeed"
                    enabled: !panel.playing
                    x: 12
                    y: 94 + Math.round(playback.gap * 2)
                    width: parent.width - 24
                    height: 36
                    Accessible.name: "Time per tick"
                    Accessible.description: panel.editHint
                    from: 50
                    to: 1000
                    stepSize: 10
                    destination: panel.session.settingDestination("pattern")
                    acceptedValue: panel.draft.speed
                    onCommit: value => panel.update({speed: Math.round(value / 10) * 10})
                }
                Trim { x: 12; y: 135 + Math.round(playback.gap * 3); width: parent.width - 24 }
                Ink { x: 14; y: 146 + Math.round(playback.gap * 4); stamp: true; text: "Frame " + (panel.shown + 1) + "   /   Transition" }
                Choice {
                    id: curve
                    objectName: "frameCurve"
                    hint: panel.editHint || "Choose how this frame blends into the next."
                    x: 12
                    y: 168 + Math.round(playback.gap * 4)
                    width: parent.width - 24
                    height: 37
                    enabled: !panel.playing
                    labels: panel.curveNames
                    current: panel.curves.indexOf(panel.current.curve)
                    onChosen: i => panel.patch({curve: panel.curves[i]})
                }
                Row {
                    x: 12
                    y: 218 + Math.round(playback.gap * 5)
                    spacing: 5
                    enabled: !panel.playing
                    Cap {
                        objectName: "shortenFrame"
                        symbol: "−"
                        width: 44
                        height: 40
                        enabled: panel.current.length > 1
                        hint: panel.editHint || (enabled ? "Shorten by one tick." : "A frame needs at least one tick.")
                        onClicked: panel.resizeFrame(panel.index, panel.current.length - 1)
                    }
                    Ink {
                        width: playback.width - 122
                        height: 40
                        display: true
                        font.pixelSize: 14
                        horizontalAlignment: Text.AlignHCenter
                        text: panel.current.length + (panel.current.length === 1 ? " tick · " : " ticks · ") + (panel.current.length * panel.draft.speed / 1000).toFixed(2) + " s"
                        objectName: "frameDuration"
                    }
                    Cap {
                        objectName: "lengthenFrame"
                        symbol: "+"
                        width: 44
                        height: 40
                        enabled: panel.current.length < 1000
                        hint: panel.editHint || (enabled ? "Lengthen by one tick." : "A frame can have up to 1,000 ticks.")
                        onClicked: panel.resizeFrame(panel.index, panel.current.length + 1)
                    }
                }
            }
            Row {
                y: parent.height - 202
                spacing: 6
                enabled: !panel.playing
                Cap {
                    width: 83
                    height: 38
                    objectName: "frameBrush"
                    text: "Brush"
                    latched: !panel.selecting
                    hint: panel.editHint || "Drag to paint. Right-click to erase. Alt+click to copy a key’s color into the brush."
                    onClicked: { panel.selecting = false; panel.selection = []; }
                }
                Cap {
                    objectName: "frameSelect"
                    width: 89
                    height: 38
                    text: panel.selection.length ? panel.selection.length + " keys" : "Select"
                    latched: panel.selecting
                    hint: panel.editHint || "Drag over keys. Hold Shift to extend. Alt+click to sample a color for the selection."
                    onClicked: panel.selecting = true
                }
                Repeater {
                    model: panel.session.palette.concat(["#ffffff", "#000000"])
                    Cap {
                        required property int index
                        id: swatch
                        required property string modelData
                        objectName: "brush_" + index
                        width: Math.floor((panel.workArea.width - 490) / (panel.session.palette.length + 2)) - 6
                        height: 38
                        latched: panel.brush === modelData
                        hint: panel.editHint || "Brush " + modelData.toUpperCase()
                        onClicked: panel.setBrush(modelData)
                        contentItem: Rectangle {
                            color: swatch.modelData
                            radius: 4
                            border.color: swatch.latched ? "#ffae66" : "#13181e"
                            border.width: swatch.latched ? 2 : 1
                        }
                    }
                }
                Cap {
                    objectName: "mixBrush"
                    width: 133
                    height: 38
                    text: panel.brush.toUpperCase()
                    leftPadding: 28
                    hint: panel.editHint || "Mix a custom brush color."
                    onClicked: (mixer.get() as ColorMixer).edit("frameBrush", panel.brush)
                    Rectangle {
                        x: 10
                        y: 10 + parent.travel
                        width: 16
                        height: 16
                        color: panel.brush
                        border.color: "#101416"
                    }
                }
                Cap {
                    objectName: "fillFrame"
                    width: 161
                    height: 38
                    text: "Fill frame"
                    hint: panel.editHint || "Replace all colors in this frame with the brush color."
                    onClicked: panel.patch({color: panel.brush, keys: {}})
                }
            }
            AnimationTimeline {
                id: timeline
                y: parent.height - 152
                height: 105
                width: parent.width
                editor: panel
            }
            Ink {
                x: 20
                width: parent.width - 40
                y: parent.height - 37
                height: 34
                font.pixelSize: 14
                color: panel.issue ? "#ffab7c" : "#ced7dc"
                objectName: "animationStatus"
                text: panel.issue || (panel.playing
                    ? panel.playbackStatus
                    : panel.selecting ? "Drag over keys and choose a color. Hold Shift to add to your selection."
                    : "Drag to paint keys. Right-click to erase. Drag frames to reorder or pull a frame’s edge to resize it.")
            }
        }
        Well {
            visible: !!panel.pending
            width: 426
            height: 119
            anchors.centerIn: parent
            base: "#16252d"
            Ink { x: 17; y: 15; text: "Discard unsaved animation changes?"; font.pixelSize: 17 }
            Row {
                x: 16
                y: 55
                spacing: 8
                Cap {
                    objectName: "keepDraft"
                    text: "Keep editing"
                    width: 193
                    onClicked: panel.pending = ""
                }
                Cap {
                    objectName: "discardDraft"
                    text: "Discard"
                    width: 193
                    onClicked: panel.leave(panel.pending)
                }
            }
        }
    }
}

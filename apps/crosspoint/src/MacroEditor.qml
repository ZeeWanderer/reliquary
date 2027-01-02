pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import "MacroSteps.js" as Steps

ToolWindow {
    id: panel
    objectName: "macroWindow"
    required property Assignments origin
    required property bool shortcutDraft
    signal dismissPickers()
    signal reviewShortcut()
    property bool leaving: false
    property var destination: null
    readonly property bool attached: origin.owns(destination)
    readonly property string detachedHint: "The original assignment is unavailable. Save a template to keep this macro."
    onAttachedChanged: {
        if (attached || !visible) return;
        recorder.stop();
        track.cancel();
        if (pending === "replace") pending = "";
    }
    minimumWidth: 954
    minimumHeight: 655
    role: host.demo ? "" : "macro"
    opening: Qt.size(1120, 740)
    caption: destination ? "Macro   /   " + destination.owner + "   /   " + destination.deviceName : "Macro"
    required property bool suspended
    readonly property Session session: origin.session
    readonly property var host: session.host
    signal library()
    signal mix(string color)
    signal chooseLaunch(string previous)
    signal savedShared(string id)
    property var book: ({})
    property bool shared: true
    property bool libraryOnly: false
    property string linkedId: ""
    readonly property int uses: book.uses?.[linkedId]?.length ?? 0
    readonly property bool replacing: shared && !!linkedId
    signal finish(string action)
    readonly property var modes: ["once", "repeat", "toggle", "sequence"]
    readonly property var labels: ["Once", "Repeat while held", "Toggle", "Sequence"]
    readonly property var lanes: ["press", "hold", "release"]
    property var draft: fresh()
    property int standardDelay: 50
    property var saved: draft
    property var initial: draft
    property var edits: []
    property var redos: []
    property int lane: 0
    property var marks: ({})
    readonly property var selection: marks[part] ?? Steps.span(-1)
    readonly property int index: selection.head
    property string problem: ""
    property string pending: ""
    readonly property string part: lanes[lane]
    readonly property var steps: draft[part]
    readonly property var row: multiple ? null : steps[index] ?? null
    readonly property MacroRecorder recordButton: recorder
    property bool compact: false
    readonly property bool hasEdges: lanes.some(k => draft[k].some(s => !!s.edge))
    readonly property bool folded: compact && fixed && hasEdges
    readonly property var groupedLanes: lanes.map(k => Steps.groups(draft[k], folded))
    readonly property var tracks: lanes.map((k, i) => {
        const pick = Steps.projection(groupedLanes[i], marks[k] ?? Steps.span(-1));
        pick.items = pick.events.map(i => draft[k][i]);
        return pick;
    })
    readonly property var picked: tracks[lane]
    readonly property var groups: groupedLanes[lane]
    readonly property int selected: picked.cursor
    readonly property int selectedCount: tracks.reduce((n, t) => n + t.visible.length, 0)
    readonly property bool multiple: selectedCount > 1 || selectedCount > picked.visible.length
    readonly property bool textStep: row?.action === "text"
    readonly property bool launchStep: !!row?.action.startsWith("launch:")
    readonly property bool editableStep: launchStep || textStep
    readonly property bool looping: draft.mode === "repeat" || draft.mode === "toggle" || (sequence && lane === 1)
    readonly property bool hasLaunch: lanes.some(k => draft[k].some(s => s.action.startsWith("launch:")))
    property var launchNames: null
    property bool staleLibrary: false
    readonly property string missingTarget: {
        if (!hasLaunch)
            return "";
        for (let i = 0; i < groupedLanes.length; ++i) {
            const at = groupedLanes[i].findIndex(group => {
                const code = group.row.action;
                return code.startsWith("launch:") && !launchNames?.[code];
            });
            if (at >= 0)
                return "Missing shortcut in " + (sequence ? sections[i] + ", " : "") + "row " + (at + 1) +
                    ". Select the row and choose Repair or remove it.";
        }
        return "";
    }
    readonly property var chosenSteps: tracks.reduce((items, t) => items.concat(t.items), [])
    readonly property int chosenCost: Steps.cost(chosenSteps)
    readonly property int insertion: (picked.events[picked.events.length - 1] ?? (steps.length - 1)) + 1
    readonly property int clipboardCost: Steps.cost(session.macroClipboard)
    readonly property string pasteBlock: !clipboardCost ? "Copy steps in a macro first."
        : clipboardCost > remainingSteps ? "Pasting would exceed " + limit + " steps. Nothing was added." : ""
    readonly property var group: groups[selected] ?? null
    readonly property bool grouped: !multiple && !!group?.keys.length
    readonly property bool single: !!row && !grouped && row.action !== "mouse:double" &&
        (row.action.startsWith("mouse:") || row.action.startsWith("key:"))
    readonly property bool canSplit: !grouped && !!row?.hold && row.action !== "wait"
    readonly property var sections: ["On press", "While held", "On release"]
    readonly property int limit: host.maxMacroSteps()
    readonly property int remainingSteps: Math.max(0, limit - count)
    readonly property int count: lanes.reduce((sum, lane) => sum + Steps.cost(draft[lane]), 0)
    readonly property bool wheel: !!row?.action.startsWith("wheel:")
    readonly property bool sequence: draft.mode === "sequence"
    readonly property bool fixed: draft.delay > 0
    readonly property bool waits: lanes.some(k => draft[k].some(s => s.action === "wait"))
    readonly property string invalid: missingTarget || (shared && staleLibrary ?
        "The shared macro changed while editing shortcuts. Reopen it to review the latest version." : host.macroProblem(draft))
    readonly property bool valid: !invalid
    readonly property bool dirty: visible && (!!composer.item?.dirty || !host.sameMacro(draft, saved))
    readonly property bool editing: !pending && !suspended && !recorder.recording && !composer.active
    readonly property bool keyCommands: visible && active && editing && !track.dragging &&
        !track.menuOpen && !(track.Window.window?.activeFocusItem instanceof TextInput)
    readonly property string help: {
        if (!count)
            return "Choose an action on the right or record keys and mouse input. Nothing plays while editing.";
        if (missingTarget)
            return missingTarget;
        if (!draft.name.trim())
            return "Give this macro a name. Use Templates to save reusable copies.";
        if (!valid)
            return invalid;
        if (multiple)
            return sequence ? "Drag onto a section to move the selection. Ctrl-click a section to keep selecting across sections."
                            : "Drag the selection to move it. Shift selects a range. Ctrl adds or removes rows. Right-click for more actions.";
        if (textStep)
            return "Double-click or press F2 to edit text. Playback needs Allow text in Assignments. The gap follows the entire block.";
        if (launchStep)
            return (looping && row.repeatLaunch ? "Each pass requests a launch, at most once per second." :
                    "This step launches once per activation.") + " Playback continues without waiting for the target to open or take focus.";
        if (!remainingSteps)
            return "This macro has reached the limit of " + limit + " steps.";
        if (grouped)
            return "Choose Show events to edit individual presses and releases. Moving or removing this row affects the whole group.";
        if (row?.edge)
            return "Down holds a key or button until its Up step. You can hold it across other actions or through a sequence.";
        if (wheel)
            return "Each tick scrolls one notch. Ticks are " + (draft.delay || 25) + " ms apart. The gap follows the last tick.";
        if (sequence)
            return "On press runs once. While held plays at least once, then repeats. On release waits for the current pass.";
        if (draft.mode === "toggle")
            return "Press again to finish the current pass. Stop macros releases all macro keys on this device immediately.";
        if (draft.mode === "repeat")
            return "Release to finish the current pass. Switching profiles stops playback immediately.";
        if (shared)
            return "Shared in " + (book.owner ?? "") + ". Changes apply to every linked control. Templates store independent copies.";
        return "Assign a copy to this control only. Editing a shared macro later will leave this copy unchanged.";
    }

    function fresh() {
        return {type:"macro", name:"", mode:"once", delay:50, press:[], hold:[], release:[]};
    }
    function snapshot() { return {draft, lane, marks, standardDelay}; }
    function remember() {
        edits = edits.slice(-31).concat(snapshot());
        redos = [];
    }
    function restore(entry) {
        draft = entry.draft;
        standardDelay = entry.standardDelay ?? (draft.delay || standardDelay);
        if (hasLaunch && !launchNames)
            launchNames = host.shortcutNames();
        lane = entry.lane;
        marks = entry.marks;
        name.text = draft.name;
        problem = "";
        Qt.callLater(reveal);
    }
    function badge(color) {
        const next = Object.assign({}, draft);
        if (color)
            next.color = color;
        else
            delete next.color;
        if (!host.sameMacro(next, draft)) {
            remember();
            draft = next;
        }
    }
    function reveal() {
        track.reveal(selected);
    }
    function commit(patch, chosen = null, section = lane) {
        const next = Object.assign({}, draft, patch);
        if (!host.sameMacro(next, draft))
            remember();
        const target = typeof chosen === "number" ? Steps.span(chosen) : chosen;
        restore({draft:next, lane:section, marks:target ? {[lanes[section]]:target} : marks});
    }
    function undo(redo = false) {
        const history = redo ? redos : edits;
        if (!history.length)
            return;
        if (redo) {
            edits = edits.concat(snapshot());
            redos = redos.slice(0, -1);
        } else {
            redos = redos.concat(snapshot());
            edits = edits.slice(0, -1);
        }
        restore(history[history.length - 1]);
    }
    function loadDraft(item) {
        if (!host.sameMacro(item, draft)) {
            remember();
            restore({draft:item, lane:0, marks:{press:Steps.span(item.press.length - 1)}});
        }
    }
    function start(id = "", fromLibrary = false) {
        if (visible) {
            present(true);
            return;
        }
        destination = origin.captureDestination();
        compact = false;
        launchNames = null;
        staleLibrary = false;
        const item = origin.action(origin.slot, origin.shifted);
        book = host.macros(origin.profileIndex);
        libraryOnly = fromLibrary;
        linkedId = fromLibrary ? id : item?.type === "macroLink" && item.library === book.library &&
            book.entries?.[item.id] ? item.id : "";
        const existing = fromLibrary ? null : session.definition(item);
        initial = book.entries?.[linkedId] ?? (existing?.type === "macro" ? existing : fresh());
        shared = !book.error && (libraryOnly || !!linkedId || !initial.name);
        saved = initial;
        standardDelay = initial.delay || 50;
        restore({draft:initial, lane:0, marks:{press:Steps.span(initial.press.length - 1)}});
        pending = "";
        problem = book.error || "";
        edits = [];
        redos = [];
        actions.reset();
        present(true);
        name.forceActiveFocus();
        name.selectAll();
    }
    function chooseMode(i) {
        const mode = modes[i];
        if (mode === draft.mode)
            return;
        if (sequence) {
            // Preserve every section. Never discard a hidden release step.
            const flat = draft.press.concat(draft.hold, draft.release);
            commit({mode, press:flat, hold:[], release:[]}, flat.length - 1, 0);
        } else if (mode === "sequence" && draft.mode === "repeat") {
            commit({mode, press:[], hold:draft.press}, draft.press.length - 1, 1);
        } else
            commit({mode});
    }
    function insert(action) {
        if (action === "shortcuts") {
            chooseLaunch("");
            return;
        }
        const input = host.macroInput(action);
        if (input.cost)
            append([{action, hold:input.hold, pause:50}], -1);
    }
    function editStep() {
        if (launchStep)
            chooseLaunch(row.action);
        else if (textStep)
            writeText(true);
    }
    function acceptLaunch(chosen, previous, changed) {
        // The shortcut library is independent of the macro draft. A rename
        // or deletion still applies if the picker closes without inserting.
        launchNames = host.shortcutNames();
        if (changed && attached && !book.error) {
            const latest = host.macros(origin.profileIndex);
            // Refresh counts only if we can keep the original edit base.
            // Never silently overwrite another edit to this same macro.
            staleLibrary = !!latest.error || latest.owner !== book.owner || latest.library !== book.library ||
                (!!linkedId && (!latest.entries[linkedId] || !host.sameMacro(latest.entries[linkedId], book.entries[linkedId])));
            if (!staleLibrary)
                book = latest;
        }
        track.focusList();
        problem = "";
        if (!chosen || chosen === previous)
            return;
        if (!launchNames[chosen] || (previous && row?.action !== previous)) {
            problem = "The shortcut or step changed. Choose the launch target again.";
            return;
        }
        if (!previous) {
            append([{action:chosen, hold:0, pause:50}], -1);
        } else {
            const copy = steps.slice();
            copy[index] = Object.assign({}, row, {action:chosen});
            commit({[part]:copy});
        }
    }
    function toggleRepeat() {
        const copy = steps.slice();
        const next = Object.assign({}, row);
        if (next.repeatLaunch)
            delete next.repeatLaunch;
        else
            next.repeatLaunch = true;
        copy[index] = next;
        commit({[part]:copy});
    }
    function writeText(existing) {
        if (!editing || (existing ? !textStep : !remainingSteps))
            return;
        problem = "";
        composer.active = true;
        composer.item.begin(existing ? row.text : null);
    }
    function finishText() {
        composer.active = false;
        track.focusList();
    }
    function saveText(value, existing) {
        if (existing) {
            const copy = steps.slice();
            copy[index] = Object.assign({}, row, {text:value});
            commit({[part]:copy});
        } else {
            append([{action:"text", text:value, hold:0, pause:50}], -1);
        }
        finishText();
    }
    function append(batch, gap) {
        if (Steps.cost(batch) > remainingSteps) {
            recorder.stop();
            problem = "The group would exceed " + limit + " steps. No part of it was added.";
            return;
        }
        const copy = steps.slice();
        let at = insertion - 1;
        if (gap >= 0 && at >= 0 && copy[at].action !== "wait")
            copy[at] = Object.assign({}, copy[at], {pause:gap});
        for (let i = 0; i < batch.length; ++i) {
            const item = batch[i];
            if (fixed && (gap >= 0 || i > 0) && item.action.startsWith("wheel:") && copy[at]?.action === item.action) {
                const ticks = (copy[at].ticks ?? 1) + (item.ticks ?? 1);
                copy[at] = Object.assign({}, item, {ticks});
            } else {
                copy.splice(++at, 0, item);
            }
        }
        const patch = {[part]:copy};
        if (batch[0].action === "wait")
            patch.delay = 0;
        commit(patch, at);
        if (!remainingSteps)
            recorder.stop();
    }
    function visit(section, keep) {
        lane = section;
        if (!keep)
            marks = {[part]:Steps.span(steps.length - 1)};
        problem = "";
        track.focusList();
        Qt.callLater(reveal);
    }
    function select(at, modifiers = 0) {
        const extend = !!(modifiers & Qt.ShiftModifier);
        const toggle = !!(modifiers & (Qt.ControlModifier | Qt.MetaModifier));
        const choice = Steps.select(groups, selection, picked, at, extend, toggle);
        marks = Object.assign({}, (toggle || extend) && at >= 0 ? marks : {}, {[part]:choice});
        problem = "";
        track.focusList();
    }
    function selectAll() {
        const next = {};
        for (const k of lanes) {
            if (draft[k].length)
                next[k] = Steps.span(0, draft[k].length - 1);
        }
        marks = next;
        problem = "";
    }
    function navigate(at, extend) {
        if (groups.length) {
            select(Math.max(0, Math.min(at, groups.length - 1)), extend ? Qt.ShiftModifier : 0);
            reveal();
        }
    }
    function copySteps() {
        if (selectedCount)
            session.macroClipboard = chosenSteps.map(s => Object.assign({}, s));
    }
    function paste(at = steps.length) {
        if (pasteBlock) {
            problem = pasteBlock;
            return;
        }
        insertSteps(session.macroClipboard, at);
    }
    function insertSteps(items, at) {
        const copy = steps.slice();
        copy.splice(at, 0, ...items);
        const patch = {[part]:copy};
        if (items.some(s => s.action === "wait"))
            patch.delay = 0;
        commit(patch, Steps.span(at, at + items.length - 1));
    }
    function changeStep(action, destination = -1, position = -1) {
        if (!selectedCount)
            return;
        if (action === "duplicate") {
            if (chosenCost <= remainingSteps)
                insertSteps(chosenSteps, insertion);
            return;
        }
        const patch = {};
        if (action === "earlier" || action === "later") {
            const next = {};
            for (let i = 0; i < lanes.length; ++i) {
                const t = tracks[i];
                if (!t.visible.length)
                    continue;
                const shifted = Steps.shift(draft[lanes[i]], t.groups, t.visible, action === "earlier" ? -1 : 1);
                patch[lanes[i]] = shifted.steps;
                next[lanes[i]] = shifted.selection;
            }
            commit(patch);
            marks = next;
            return;
        }
        if (action === "cut")
            copySteps();
        for (let i = 0; i < lanes.length; ++i) {
            const removed = new Set(tracks[i].events);
            patch[lanes[i]] = draft[lanes[i]].filter((s, j) => !removed.has(j));
        }
        if (destination < 0) {
            const nearest = Math.min(picked.events[0] ?? -1, patch[part].length - 1);
            commit(patch, nearest);
            return;
        }
        const target = patch[lanes[destination]];
        // Drop positions refer to the original list. Each removed event
        // before the drop point shifts the destination back by one.
        const at = position < 0 ? target.length :
            position - tracks[destination].events.filter(i => i < position).length;
        target.splice(at, 0, ...chosenSteps);
        commit(patch, Steps.span(at, at + chosenSteps.length - 1), destination);
    }
    function setEdge(mode) {
        const copy = steps.slice();
        if (mode === 3) {
            const parts = Steps.split(row);
            if (parts.length - 1 > remainingSteps) {
                problem = "Splitting this action would exceed " + limit + " steps.";
                return;
            }
            copy.splice(index, 1, ...parts);
        } else {
            const next = Object.assign({}, row);
            if (mode === 0) {
                delete next.edge;
                next.hold = next.hold || 50;
            } else {
                next.edge = mode === 1 ? "down" : "up";
                next.hold = 0;
            }
            copy[index] = next;
        }
        compact = false;
        commit({[part]:copy});
    }
    function editTime(down) {
        const input = down ? hold : gap;
        if (!input.visible || !input.enabled)
            return false;
        input.forceActiveFocus(Qt.MouseFocusReason);
        return true;
    }
    function timing(field, ms) {
        if (field === "delay") {
            commit({delay:ms});
        } else if (row && (!fixed || field === "ticks")) {
            const copy = steps.slice();
            copy[index] = Object.assign({}, row, {[field]:ms});
            if (field === "ticks" && ms === 1)
                delete copy[index].ticks;
            commit({[part]:copy});
        }
    }
    function ask(action) {
        present(true);
        recorder.stop();
        if (pending) {
            keepEditing();
            return;
        }
        if (dirty) {
            pending = action;
            return;
        }
        leave(action);
    }
    function keepEditing() {
        pending = "";
        if (composer.active)
            composer.item.focusText();
    }
    function leave(action) {
        pending = "";
        leaving = true;
        close();
        leaving = false;
        if (action !== "cancel")
            Qt.callLater(() => finish(action));
    }
    function assign(confirm = false) {
        if (!valid || !session.saved || !origin.owns(destination))
            return;
        if (hasLaunch) {
            launchNames = host.shortcutNames();
            if (!valid) {
                pending = "";
                return;
            }
        }
        pending = "";
        let value = draft;
        if (shared) {
            if (!confirm && uses && !host.sameMacro(book.entries[linkedId], draft)) {
                pending = "replace";
                return;
            }
            const result = host.updateMacro(origin.profileIndex, book, linkedId, draft);
            if (result.error) {
                problem = result.error;
                return;
            }
            value = result.ref;
            linkedId = result.id;
            session.libraryChanged();
            savedShared(linkedId);
            if (libraryOnly) {
                leave("cancel");
                return;
            }
            book = host.macros(origin.profileIndex);
        }
        if (origin.assignTo(destination, value))
            leave("cancel");
        else
            problem = host.error || "Could not save this assignment. Check the active profile.";
    }
    onClosing: event => {
        if (leaving) return;
        if (activeFocusItem instanceof Time)
            track.focusList();
        recorder.stop();
        if (shortcutDraft) {
            event.accepted = false;
            reviewShortcut();
            return;
        }
        dismissPickers();
        if (dirty) {
            event.accepted = false;
            pending = "cancel";
        }
    }
    onVisibleChanged: {
        if (visible || !initialized) return;
        recorder.stop();
        track.cancel();
        composer.active = false;
        edits = [];
        redos = [];
    }
    Shortcut {
        sequence: "Escape"
        enabled: panel.visible && !panel.suspended && !recorder.recording && !track.menuOpen
        onActivated: {
            if (composer.active && !panel.pending)
                composer.item.cancelEditing();
            else if (track.dragging)
                track.cancel();
            else
                panel.ask("cancel");
        }
    }
    Shortcut {
        sequence: "Ctrl+Z"
        enabled: panel.keyCommands
        onActivated: panel.undo()
    }

    component Input: C.TextField {
        color: enabled ? "#c3f8e9" : "#809697"
        font.family: "Lato"
        font.pixelSize: 15
        leftPadding: 10
        height: 36
        selectByMouse: true
        placeholderTextColor: "#90bcb4"
        background: Well { radius: 5; base: "#112529" }
    }
    component Time: Input {
        id: time
        required property string field
        required property int value
        readonly property int ceiling: field === "ticks" ? panel.remainingSteps + (panel.row?.ticks ?? 1) : panel.host.maxMacroTime()
        readonly property bool inRange: !!text.length && Number(text) <= ceiling && (field === "pause" || Number(text) > 0)
        property var original: null
        width: 94
        font.pixelSize: 14
        rightPadding: 6
        color: activeFocus && !inRange ? "#ffae76" : "#c3f8e9"
        objectName: "macroTime_" + field
        inputMethodHints: Qt.ImhDigitsOnly
        validator: RegularExpressionValidator { regularExpression: /[0-9]*/ }
        maximumLength: field === "ticks" ? 3 : 9
        text: value
        // A number is one edit. Never apply the previous row's digits to
        // a new selection when a dialog or a section change takes focus.
        onTextEdited: if (!original) original = {draft:panel.draft, row:panel.row}
        onActiveFocusChanged: {
            if (activeFocus) {
                selectAll();
                return;
            }
            const before = original;
            original = null;
            if (before && inRange && panel.visible && before.draft === panel.draft &&
                (field === "delay" || before.row === panel.row))
                panel.timing(field, field === "delay" ? Math.max(25, Number(text)) : Number(text));
            text = Qt.binding(() => value.toString());
        }
        onAccepted: track.focusList()
        Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Escape
        Keys.onEscapePressed: {
            original = null;
            track.focusList();
        }
        Help { text: time.field === "ticks" ? "Scroll one to " + time.ceiling + " notches. Each notch counts as one step." :
            time.field === "delay" ? "Milliseconds between events. Values below 25 ms round up to 25." :
            time.field === "pause" ? "Wait after release in milliseconds. Zero between actions uses a 25 ms gap." : "Time held in milliseconds." }
    }

    Item {
        parent: panel.workArea
        anchors.fill: parent
        Ink {
            x: 4
            width: 204
            height: 38
            display: true
            font.pixelSize: 18
            text: panel.libraryOnly ? panel.book.owner ?? "" : "Macro  /  " + (panel.destination?.slotLabel ?? "") + (panel.destination?.shifted ? "  G-Shift" : "")
        }
        Input {
            id: name
            x: 207
            width: parent.width - 642
            objectName: "macroName"
            maximumLength: 64
            placeholderText: "Macro name"
            enabled: panel.editing
            onTextEdited: {
                panel.draft = Object.assign({}, panel.draft, {name: text.trim()});
                panel.redos = [];
                panel.problem = "";
            }
        }
        Cap {
            x: name.x + name.width + 7
            width: 41
            height: 38
            text: "M"
            objectName: "macroColor"
            plastic: panel.draft.color ?? "#464e56"
            ink: plastic.hslLightness > .53 ? "#11191c" : "#ffffff"
            enabled: panel.editing
            hint: "Color the macro label. Right-click to remove the color."
            onClicked: panel.mix(panel.draft.color ?? "#91b6b4")
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: panel.badge("")
            }
        }
        Row {
            anchors.right: parent.right
            spacing: 7
            Cap {
                objectName: "macroLibrary"
                width: 137
                height: 38
                text: "Templates…"
                enabled: panel.editing
                hint: "Save a named copy or load a macro to edit here."
                onClicked: panel.library()
            }
            Cap {
                width: 105
                height: 38
                objectName: "macroCancel"
                text: "Cancel"
                enabled: !panel.pending && !composer.active
                onClicked: panel.ask("cancel")
            }
            Cap {
                width: 123
                height: 38
                objectName: "macroAssign"
                text: panel.libraryOnly ? "Save" : panel.replacing ? "Update linked" : panel.shared ? "Save + link" : "Assign copy"
                ivory: enabled
                enabled: panel.attached && panel.editing && panel.valid && panel.session.saved && (!panel.replacing || panel.dirty)
                hint: !panel.attached ? panel.detachedHint : panel.libraryOnly || panel.replacing ? "Save in " + panel.book.owner + " for all linked controls." :
                    "Store this macro on " + (panel.destination?.slotLabel ?? "") + " in " + (panel.destination?.owner ?? "") + "."
                onClicked: panel.assign()
            }
        }
        Item {
            id: sequencePane
            y: 52
            width: Math.round(444 + (parent.width - 902) * .56)
            height: parent.height - 191
            enabled: panel.editing
            Choice {
                id: mode
                objectName: "macroMode"
                width: 186
                height: 36
                labels: panel.labels
                current: panel.modes.indexOf(panel.draft.mode)
                hint: panel.sequence ? "Leaving Sequence combines the three sections in order." : "Choose how this macro starts and stops."
                onChosen: i => panel.chooseMode(i)
            }
            Cap {
                x: 193
                width: 144
                height: 36
                objectName: "macroTiming"
                text: panel.fixed ? "Standard delay" : "Custom delays"
                hint: panel.waits ? "Remove inserted delays to use one standard delay." : "Switch between one delay and each step’s own timing."
                latched: panel.fixed
                enabled: !panel.waits
                onClicked: panel.commit({delay:panel.fixed ? 0 : panel.standardDelay})
            }
            Time {
                x: 345
                width: 94
                rightPadding: 21
                leftPadding: 6
                font.pixelSize: 12
                value: panel.draft.delay
                field: "delay"
                visible: panel.fixed
                Ink {
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    height: parent.height
                    font.pixelSize: 11
                    color: "#90bcb4"
                    text: "ms"
                }
            }
            Ink {
                x: 344
                height: 36
                text: "Per step"
                stamp: true
                visible: !panel.fixed
            }
            MacroTrack {
                id: track
                y: 43
                width: parent.width
                height: parent.height - 89
                editor: panel
            }
            Ink {
                x: 4
                y: parent.height - 37
                height: 36
                width: parent.width - 8
                objectName: "macroSelection"
                visible: panel.multiple && !composer.active
                display: true
                font.pixelSize: 14
                text: panel.selectedCount + (panel.selectedCount === 1 ? " row" : " rows") + " selected · "
                    + panel.chosenCost + (panel.chosenCost === 1 ? " step" : " steps")
                    + (panel.sequence ? " · " + panel.tracks.filter(t => t.visible.length).length + " of 3 sections" : "")
            }
            Ink {
                x: 4
                y: parent.height - 37
                height: 36
                width: parent.width - 8
                visible: composer.active
                display: true
                font.pixelSize: 14
                text: (composer.item?.existing ? "Editing step " + (panel.index + 1) : "Inserting step " + (panel.insertion + 1)) +
                      (panel.sequence ? " · " + panel.sections[panel.lane] : "")
            }
            Row {
                visible: !panel.multiple && !composer.active
                y: parent.height - 37
                spacing: 8
                Choice {
                    width: 116
                    height: 36
                    objectName: "macroEdge"
                    visible: panel.single
                    labels: panel.canSplit ? ["Tap", "Down", "Up", "Split pair"] : ["Tap", "Down", "Up"]
                    current: panel.row?.edge === "down" ? 1 : panel.row?.edge === "up" ? 2 : 0
                    hint: "Tap presses and releases. Choose Down or Up to edit one event or split a tap into two steps."
                    onChosen: i => panel.setEdge(i)
                }
                Cap {
                    width: 116
                    height: 36
                    objectName: "macroSplit"
                    visible: !panel.single && panel.canSplit
                    text: "Split keys"
                    hint: "Turn the shortcut into individual key presses and releases."
                    onClicked: panel.setEdge(3)
                }
                Cap {
                    width: 116
                    height: 36
                    objectName: "macroTextEdit"
                    visible: panel.textStep
                    text: "Edit text…"
                    hint: "Change this text or append emoji. F2 also opens the editor."
                    onClicked: panel.writeText(true)
                }
                Cap {
                    width: 126
                    height: 36
                    objectName: "macroLaunchEdit"
                    visible: panel.launchStep
                    text: panel.launchNames?.[panel.row?.action] ? "Edit launch…" : "Repair…"
                    hint: "Choose a different shortcut or edit its shared target. Double-click the row or press F2."
                    onClicked: panel.editStep()
                }
                Cap {
                    width: 115
                    height: 36
                    objectName: "macroLaunchRepeat"
                    text: "Each pass"
                    visible: panel.launchStep && panel.looping
                    latched: !!panel.row?.repeatLaunch
                    hint: "Off launches once per activation. On requests a launch each pass, with at least 1 second between launches of this step."
                    onClicked: panel.toggleRepeat()
                }
                Ink {
                    visible: panel.wheel || (!panel.fixed && !!panel.row?.hold)
                    width: 54
                    height: 36
                    text: panel.wheel ? "Ticks" : panel.row?.action === "wait" ? "Delay" : "Down"
                }
                Time { field: "ticks"; width: 58; value: panel.row?.ticks ?? 1; visible: panel.wheel }
                Time { id: hold; field: "hold"; value: panel.row?.hold ?? 50; visible: !panel.fixed && !!panel.row?.hold }
                Ink { width: 42; height: 36; text: "Gap"; visible: gap.visible }
                Time { id: gap; field: "pause"; value: panel.row?.pause ?? 50; visible: !panel.fixed && !!panel.row && panel.row.action !== "wait" }
                Ink {
                    height: 36
                    visible: !panel.wheel && !panel.launchStep && (panel.fixed || !panel.row)
                    width: panel.grouped ? 442 : 310
                    text: !panel.row ? "Select a step to edit it." : panel.grouped ?
                        panel.steps.slice(panel.group.start, panel.group.end + 1)
                            .map(s => panel.host.actionLabel(s.action) + (s.edge === "down" ? " ↓" : " ↑")).join("     ") :
                        "Use custom delays to edit timing."
                    display: panel.grouped
                    font.pixelSize: 14
                }
            }
        }
        Loader {
            id: composer
            anchors.fill: actions
            active: false
            enabled: !panel.pending && !panel.suspended
            focus: active
            sourceComponent: MacroText {
                onSave: (value, existing) => panel.saveText(value, existing)
                onCancel: panel.finishText()
                onRemove: { panel.changeStep("remove"); panel.finishText(); }
            }
        }
        RecordingPad {
            recorder: panel.recordButton
            anchors.fill: actions
            visible: recorder.recording
        }
        ActionList {
            id: actions
            x: sequencePane.width + 16
            y: sequencePane.y
            width: parent.width - x
            height: sequencePane.height - 1
            session: panel.session
            remainingSteps: panel.remainingSteps
            visible: !recorder.recording && !composer.active
            enabled: panel.editing
            onChosen: code => { panel.insert(code); mods = 0; }
        }
        Well {
            y: parent.height - 129
            width: parent.width
            height: 51
            base: "#141e23"
            Ink {
                x: 12
                width: parent.width - 24
                height: parent.height
                font.pixelSize: 14
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                objectName: "macroStatus"
                color: panel.pending || (composer.active ? !!composer.item?.problem :
                       !panel.attached || panel.problem || recorder.recording || (panel.count && panel.draft.name && !panel.valid))
                       ? "#ffbe87" : "#c1dfd8"
                text: panel.pending === "replace" ? "Update " + panel.uses + " linked control" + (panel.uses === 1 ? "" : "s") +
                    " in " + panel.book.owner + "? See Shared macros for every linked profile." :
                    panel.pending ? "Discard this draft? Your assigned macro stays as it was." :
                    composer.active ? composer.item?.problem || composer.item?.guidance || "" :
                    recorder.recording ? "Recording keys and mouse buttons. Release all inputs before pressing Escape or Stop recording." :
                    !panel.attached ? panel.detachedHint : track.feedback || panel.problem || panel.help
            }
        }
        Row {
            y: parent.height - 68
            spacing: 7
            visible: !panel.pending
            Cap {
                objectName: "macroUndo"
                width: 64
                height: 40
                text: "Undo"
                enabled: panel.editing && !!panel.edits.length
                hint: !panel.editing ? "Finish the current step or recording before undoing an edit."
                    : enabled ? "Undo the last change to this macro." : "No edits to undo."
                onClicked: panel.undo()
            }
            Cap {
                objectName: "macroReset"
                width: 64
                height: 40
                text: "Reset"
                enabled: panel.editing && !panel.host.sameMacro(panel.initial, panel.draft)
                hint: "Return to the macro from when you opened this editor."
                onClicked: panel.loadDraft(panel.initial)
            }
            Cap {
                objectName: "macroWait"
                width: 70
                height: 40
                text: "Delay"
                enabled: panel.editing && panel.remainingSteps > 0
                hint: "Insert a delay and switch to individual timing."
                onClicked: panel.append([{action:"wait", hold:250, pause:0}], -1)
            }
            Cap {
                objectName: "macroText"
                width: 111
                height: 40
                text: "Text + emoji"
                enabled: panel.editing && panel.remainingSteps > 0
                latched: composer.active
                hint: "Insert a plain text block after the selected steps."
                onClicked: panel.writeText(false)
            }
            Cap {
                objectName: "macroCompact"
                width: 107
                height: 40
                text: panel.folded ? "Show events" : "Group keys"
                latched: panel.folded
                enabled: panel.editing && panel.fixed && panel.hasEdges
                hint: "Group paired keyboard events for display with standard delay. Playback stays the same."
                onClicked: { panel.compact = !panel.compact; Qt.callLater(panel.reveal); }
            }
        }
        MacroRecorder {
            id: recorder
            host: panel.host
            remainingSteps: panel.remainingSteps
            x: actions.x
            y: parent.height - 68
            width: 162
            height: 40
            enabled: !panel.pending && panel.remainingSteps > 0 && !panel.suspended && !composer.active
            visible: !panel.pending
            onBatch: (batch, gap) => panel.append(batch, gap)
            onIssue: message => panel.problem = message
        }
        Cap {
            x: actions.x + 176
            y: parent.height - 68
            width: parent.width - x
            height: 40
            visible: !panel.pending && !panel.libraryOnly && !recorder.recording
            objectName: "macroShare"
            latched: panel.shared
            enabled: panel.editing && !panel.book.error
            text: panel.shared ? "Linked  ·  " + panel.book.owner : "This slot only"
            hint: panel.shared ? "Switch to a private copy. Saving will detach this control." :
                "Share this macro across the profiles of " + panel.book.owner + "."
            onClicked: panel.shared = !panel.shared
        }
        Ink {
            x: actions.x + 176
            y: parent.height - 68
            width: parent.width - x
            height: 40
            visible: !panel.pending && (panel.libraryOnly || recorder.recording)
            font.pixelSize: 14
            text: recorder.recording ? (recorder.chord || "Waiting for input") : panel.uses + " linked controls"
        }
        Row {
            y: parent.height - 68
            visible: !!panel.pending
            spacing: 8
            Cap {
                width: 140
                height: 40
                objectName: "macroStay"
                text: "Keep editing"
                onClicked: panel.keepEditing()
            }
            Cap {
                width: 137
                height: 40
                objectName: panel.pending === "replace" ? "macroConfirmUpdate" : "macroDiscard"
                orange: true
                text: panel.pending === "replace" ? "Update linked" : "Discard"
                onClicked: panel.pending === "replace" ? panel.assign(true) : panel.leave(panel.pending)
            }
        }
    }
}

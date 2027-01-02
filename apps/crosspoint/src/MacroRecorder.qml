pragma ComponentBehavior: Bound
import QtQuick
import "MacroSteps.js" as Steps

Cap {
    id: recorder
    required property var host
    required property int remainingSteps
    signal batch(var rows, int previousGap)
    signal issue(string message)
    property bool recording: false
    property string chord: ""
    property var held: []
    property var pending: []
    property int pendingCost: 0
    property double lastEvent: 0
    property int gap: -1
    property int horizontal: 0
    property int vertical: 0
    text: recording ? "Stop recording" : "Record input"
    objectName: "macroRecord"
    orange: recording
    latched: recording
    hint: recording ? "Release all keys and buttons to keep the last group. Escape also stops recording."
                    : "Record key presses and releases. Use the recording pad for mouse buttons and scrolling."

    function stop() {
        finish("");
    }
    function finish(reason) {
        if (!recording)
            return;
        const unfinished = pending.length > 0;
        recording = false;
        held = [];
        pending = [];
        pendingCost = 0;
        chord = "";
        lastEvent = 0;
        gap = -1;
        horizontal = vertical = 0;
        if (reason)
            issue(reason + (unfinished ? " The unfinished group was discarded." : ""));
        else if (unfinished)
            issue("Discarded the unfinished group. Release all keys and buttons before stopping.");
    }

    // Only balanced groups leave this control. This keeps interruption and
    // undo atomic even when several keys and buttons overlap a scroll.
    function append(row) {
        // Each held input still needs a release, even when a single
        // wheel report contributes several ticks to this group.
        const cost = pendingCost + Steps.stepCost(row);
        if (cost + held.length > remainingSteps) {
            finish("Not enough steps left. Recording stopped.");
            return;
        }
        const now = Date.now();
        const elapsed = lastEvent ? Math.max(1, Math.min(host.maxMacroTime(), now - lastEvent)) : -1;
        if (pending.length)
            pending[pending.length - 1].pause = elapsed;
        else
            gap = elapsed;
        lastEvent = now;
        pendingCost = cost;
        pending.push(row);
        if (!held.length) {
            const rows = pending;
            pending = [];
            pendingCost = 0;
            batch(rows, gap);
        }
    }
    function edge(action, down, source = action) {
        if (!recording || !activeFocus)
            return;
        const i = held.findIndex(input => input.source === source);
        if (down) {
            if (i >= 0)
                return;
            if (!action || action === "?") {
                finish("Unsupported input. Choose an action from the list instead.");
                return;
            }
            if (held.some(input => input.action === action)) {
                finish("Record only one side of each modifier at a time.");
                return;
            }
            held.push({source, action});
        } else {
            if (i < 0)
                return;
            action = held.splice(i, 1)[0].action;
        }
        chord = held.map(input => host.actionLabel(input.action)).join(" + ");
        append({action, edge: down ? "down" : "up", hold: 0, pause: 0});
    }
    function keyboard(event, down) {
        if (!recording || !activeFocus)
            return;
        event.accepted = true;
        if (event.isAutoRepeat)
            return;
        if (event.key === Qt.Key_Escape) {
            stop();
            return;
        }
        // The logical symbol may change if Shift is released first.
        const action = host.recordedKey(event.key, event.modifiers);
        edge(action, down, event.nativeScanCode || action);
    }
    function scroll(delta, horizontalAxis) {
        const ticks = Math.trunc(delta / 120);
        if (!ticks)
            return delta;
        // In Qt a positive horizontal angle is a turn to the left.
        const direction = horizontalAxis ? (ticks > 0 ? "left" : "right") : (ticks > 0 ? "up" : "down");
        const row = {action: "wheel:" + direction, hold: 0, pause: 0};
        if (Math.abs(ticks) > 1)
            row.ticks = Math.abs(ticks);
        append(row);
        return recording ? delta % 120 : 0;
    }
    function wheelInput(event) {
        if (!recording || !activeFocus)
            return;
        event.accepted = true;
        const sign = event.inverted ? -1 : 1;
        vertical = scroll(vertical + sign * event.angleDelta.y, false);
        if (recording)
            horizontal = scroll(horizontal + sign * event.angleDelta.x, true);
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        enabled: recorder.recording
        onWheel: event => recorder.wheelInput(event)
    }
    onClicked: {
        if (recording) {
            stop();
        } else {
            forceActiveFocus();
            issue("");
            recording = activeFocus;
        }
    }
    onActiveFocusChanged: if (!activeFocus) stop()
    onVisibleChanged: if (!visible) stop()
    onEnabledChanged: if (!enabled) stop()
    Keys.onShortcutOverride: event => event.accepted = recording
    Keys.onPressed: event => keyboard(event, true)
    Keys.onReleased: event => keyboard(event, false)
}

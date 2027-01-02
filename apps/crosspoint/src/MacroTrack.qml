pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: track
    required property var editor
    readonly property bool dragging: touch.dragging
    readonly property bool menuOpen: menu.visible
    readonly property int rowHeight: 36
    readonly property int stride: rowHeight + rows.spacing
    readonly property string feedback: {
        if (dragging) {
            if (touch.destination >= 0)
                return "Move to the end of " + editor.sections[touch.destination] + ". Escape cancels.";
            if (touch.boundary < 0)
                return "Release outside the list to cancel.";
            return editor.sequence ? "Drop on the marker or drag onto another section. Escape cancels."
                                   : "Drop on the marker to move the selection. Escape cancels.";
        }
        if (copied.running)
            return "Copied " + editor.clipboardCost + (editor.clipboardCost === 1 ? " step." : " steps.") +
                   " Paste appends to the open section. Right-click a step to paste after it.";
        return "";
    }

    function reveal(at) {
        scroll.interrupt();
        if (at >= 0)
            rows.positionViewAtIndex(at, ListView.Contain);
    }
    function focusList() {
        forceActiveFocus(Qt.MouseFocusReason);
    }
    function cancel() {
        touch.reset();
        copied.stop();
        menu.close();
    }
    function canShift(direction) {
        return editor.tracks.some(t => t.visible.some((v, i) => direction < 0 ?
            v > i : v < t.groups.length - t.visible.length + i));
    }
    function textPreview(value) {
        // Keep each row to one line, even for a block of whitespace.
        const sample = value.slice(0, 60).replace(/[\ud800-\udbff]$/, "");
        return "Text  “" + sample.replace(/\n/g, "↵").replace(/\t/g, "⇥") + (sample.length < value.length ? "…" : "") + "”";
    }
    function command(action) {
        copied.stop();
        if (action === "all")
            editor.selectAll();
        else if (action === "edit")
            editor.editStep();
        else if (action === "redo")
            editor.undo(true);
        else if (action === "paste" || action === "after")
            editor.paste(action === "after" ? editor.insertion : editor.steps.length);
        else if (editor.selectedCount) {
            if (action === "copy")
                editor.copySteps();
            else
                editor.changeStep(action);
            if (action === "copy" || action === "cut")
                copied.restart();
        }
    }
    Timer { id: copied; interval: 1700 }
    Connections {
        target: track.editor
        function onMarksChanged() { copied.stop(); }
        function onEditingChanged() { if (!track.editor.editing) track.cancel(); }
    }
    Connections {
        target: track.Window.window
        function onActiveChanged() { if (!track.Window.window?.active) track.cancel(); }
    }
    Shortcut { enabled: track.editor.keyCommands; sequence: "Ctrl+A"; onActivated: track.command("all") }
    Shortcut { enabled: track.editor.keyCommands; sequence: "Ctrl+C"; onActivated: track.command("copy") }
    Shortcut { enabled: track.editor.keyCommands; sequence: "Ctrl+X"; onActivated: track.command("cut") }
    Shortcut { enabled: track.editor.keyCommands; sequence: "Ctrl+V"; onActivated: track.command("paste") }
    Shortcut { enabled: track.editor.keyCommands; sequence: "Ctrl+Shift+Z"; onActivated: track.command("redo") }
    Shortcut { enabled: track.editor.keyCommands; sequences: ["Delete", "Backspace"]; onActivated: track.command("remove") }
    Keys.onPressed: event => {
        if (!editor.keyCommands)
            return;
        const at = editor.selected;
        const extend = !!(event.modifiers & Qt.ShiftModifier);
        if (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
            editor.navigate(at + (event.key === Qt.Key_Up ? -1 : 1), extend);
        else if (event.key === Qt.Key_Home || event.key === Qt.Key_End)
            editor.navigate(event.key === Qt.Key_Home ? 0 : editor.groups.length - 1, extend);
        else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && extend))
            menu.show(140, 180);
        else if (editor.editableStep &&
                 (event.key === Qt.Key_F2 || event.key === Qt.Key_Return || event.key === Qt.Key_Enter))
            editor.editStep();
        else
            return;
        event.accepted = true;
    }

    Row {
        visible: track.editor.sequence
        spacing: 6
        Repeater {
            id: sections
            model: track.editor.sections
            Cap {
                id: tab
                required property int index
                required property string modelData
                readonly property var stateForLane: track.editor.tracks[index]
                readonly property int amount: stateForLane.visible.length
                objectName: "macroPart_" + index
                text: modelData + "   " + (amount && track.editor.multiple ? amount + "/" : "") + stateForLane.groups.length
                size: text.length > 18 ? 12 : 14
                latched: index === track.editor.lane
                orange: touch.destination === index
                width: Math.floor((track.width - 12) / 3)
                height: 34
                hint: "Ctrl-click to keep selections in other sections. Drop rows here to move them to the end."
                onClicked: track.editor.visit(index, false)
                down: pressed || add.pressed
                MouseArea {
                    id: add
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    onClicked: event => track.editor.visit(tab.index, !!(event.modifiers & (Qt.ControlModifier | Qt.MetaModifier)))
                }
            }
        }
    }
    Ink {
        visible: !track.editor.sequence
        x: 5
        width: parent.width - 5
        height: 34
        stamp: true
        text: "Steps   /   " + track.editor.count + " of " + track.editor.limit +
            (track.editor.count === track.editor.steps.length ? "" : "   ·   expanded for playback")
    }
    Well {
        id: well
        y: 40
        width: parent.width
        height: parent.height - 82
        base: "#142328"
        Ink { x: 14; y: 3; height: 24; stamp: true; text: "Action" }
        Ink { x: parent.width - 206; y: 3; width: 88; height: 24; stamp: true; text: "Down · ms"; horizontalAlignment: Text.AlignRight }
        Ink { x: parent.width - 113; y: 3; width: 83; height: 24; stamp: true; text: "Gap · ms"; horizontalAlignment: Text.AlignRight }
        Ink {
            anchors.centerIn: parent
            visible: !rows.count
            text: track.editor.sequence ? "No steps in this section" : "No steps yet"
            color: "#b1c8c6"
        }
    }
    ListView {
        id: rows
        objectName: "macroRows"
        anchors.fill: well
        anchors.margins: 6
        anchors.topMargin: 29
        spacing: 3
        model: track.editor.groups
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        delegate: Cap {
            id: eventRow
            required property int index
            required property var modelData
            readonly property var step: modelData.row
            readonly property bool bundled: modelData.keys.length > 0
            readonly property bool last: modelData.end + 1 === track.editor.steps.length
            readonly property int effectiveGap: step.action === "wait" ? 0 :
                track.editor.host.macroGap(track.editor.draft.delay, step.pause, last, track.editor.looping,
                    last && track.editor.lane === 0 && track.editor.draft.hold.length > 0)
            readonly property bool block: step.action === "text"
            readonly property bool launch: step.action.startsWith("launch:")
            readonly property string launchName: launch ? track.editor.launchNames?.[step.action] ?? "" : ""
            objectName: "macroStep_" + index
            width: rows.width - scroll.gutter
            height: track.rowHeight
            latched: track.editor.picked.visible.includes(index)
            orange: (block || (launch && !launchName)) && !latched
            down: pressed || (touch.startIndex === index && !track.dragging)
            showHint: !track.dragging && !menu.visible
            focusPolicy: Qt.NoFocus
            text: launch ? (launchName ? (track.editor.looping && step.repeatLaunch ? "Launch ↻  " : "Launch  ") + launchName
                                        : "Missing shortcut")
                          : block ? track.textPreview(step.text)
                          : bundled ? modelData.keys.map(k => track.editor.host.actionLabel(k)).join(" + ")
                          : track.editor.host.actionLabel(step.action) + (step.ticks ? "  × " + step.ticks : "")
                            + (step.edge === "down" ? "  ↓ Down" : step.edge === "up" ? "  ↑ Up" : "")
            hint: text + (launch ? " · Double-click to edit or replace the linked shortcut." :
                block ? " · Double-click to edit this text." :
                bundled ? " · Choose Show events to see the release order." :
                " · Shift selects a range. Ctrl toggles a row. Drag to move.")
            onClicked: track.editor.select(index)
            contentItem: Item {
                Ink { x: 9; width: 27; height: parent.height; text: eventRow.index + 1; color: eventRow.ink; font.pixelSize: 12 }
                Ink { x: 40; width: track.width - 261; height: parent.height; text: eventRow.text; color: eventRow.ink }
                Ink {
                    x: track.width - 216
                    width: 86
                    height: parent.height
                    horizontalAlignment: Text.AlignRight
                    color: eventRow.ink
                    font.pixelSize: 14
                    text: !eventRow.step.hold ? "—" : track.editor.draft.delay || eventRow.step.hold
                }
                Ink {
                    x: track.width - 121
                    width: 80
                    height: parent.height
                    horizontalAlignment: Text.AlignRight
                    color: eventRow.ink
                    font.pixelSize: 14
                    text: eventRow.effectiveGap || "—"
                }
            }
        }
    }
    // The grab belongs to the viewport. Even a long drag that recycles
    // the original delegate retains the source selection until release.
    MouseArea {
        id: touch
        x: rows.x
        y: rows.y
        width: rows.width - scroll.gutter
        height: rows.height
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true
        property int startIndex: -1
        property point origin
        property bool dragging: false
        property int destination: -1
        property int boundary: -1
        readonly property int direction: !dragging || boundary < 0 ? 0 :
            mouseY < 14 ? -1 : mouseY > height - 14 ? 1 : 0
        cursorShape: dragging ? (boundary >= 0 || destination >= 0 ? Qt.ClosedHandCursor : Qt.ForbiddenCursor) : Qt.PointingHandCursor
        function reset() {
            startIndex = boundary = destination = -1;
            dragging = false;
        }
        function hit(x, y) {
            return rows.indexAt(x + rows.contentX, y + rows.contentY);
        }
        function aim() {
            boundary = destination = -1;
            if (mouseX < 0 || mouseX > width)
                return;
            if (mouseY >= -4 && mouseY <= height + 4) {
                boundary = Math.max(0, Math.min(rows.count, Math.floor((mouseY + scroll.offset + track.stride / 2) / track.stride)));
            } else if (track.editor.sequence) {
                for (let i = 0; i < sections.count; ++i) {
                    const tab = sections.itemAt(i);
                    const at = tab.mapFromItem(touch, mouseX, mouseY);
                    if (tab.contains(at)) {
                        destination = i;
                        break;
                    }
                }
            }
        }
        Timer {
            repeat: true
            interval: 75
            running: touch.direction !== 0
            onTriggered: {
                scroll.seek(scroll.offset + touch.direction * track.stride);
                touch.aim();
            }
        }
        onPressed: event => {
            scroll.interrupt();
            track.focusList();
            const at = hit(event.x, event.y);
            if (event.button === Qt.RightButton) {
                if (at < 0 || !track.editor.picked.visible.includes(at))
                    track.editor.select(at);
                menu.show(event.x + x, event.y + y);
                return;
            }
            origin = Qt.point(event.x, event.y);
            startIndex = at;
            if (at < 0)
                track.editor.select(-1);
        }
        onPositionChanged: event => {
            if (startIndex < 0)
                return;
            if (!dragging && Math.hypot(event.x - origin.x, event.y - origin.y) >= Application.styleHints.startDragDistance) {
                if (!track.editor.picked.visible.includes(startIndex))
                    track.editor.select(startIndex, event.modifiers);
                dragging = true;
            }
            if (dragging)
                aim();
        }
        onCanceled: reset()
        onDoubleClicked: event => {
            event.accepted = false;
            if (event.button !== Qt.LeftButton || event.modifiers || hit(event.x, event.y) !== track.editor.selected)
                return;
            if (!track.editor.fixed && event.x >= track.width - 216) {
                event.accepted = track.editor.editTime(event.x < track.width - 124);
            } else if (track.editor.editableStep) {
                event.accepted = true;
                track.editor.editStep();
            }
            if (event.accepted)
                reset();
        }
        onReleased: event => {
            if (startIndex < 0)
                return;
            const from = startIndex;
            const move = dragging;
            if (move)
                aim();
            const lane = destination;
            const before = boundary;
            reset();
            if (move) {
                if (lane >= 0)
                    track.editor.changeStep("move", lane);
                else if (before >= 0)
                    track.editor.changeStep("move", track.editor.lane, track.editor.groups[before]?.start ?? track.editor.steps.length);
            } else if (hit(event.x, event.y) === from) {
                track.editor.select(from, event.modifiers);
            }
        }
    }
    Rectangle {
        visible: touch.boundary >= 0
        x: rows.x
        width: touch.width
        height: 3
        y: Math.round(rows.y + Math.max(-2, Math.min(rows.height - 1, touch.boundary * track.stride - scroll.offset - 2)))
        color: "#ff9852"
        radius: 1.5
    }
    ListScroll { id: scroll; view: rows; reordering: touch.dragging }

    Row {
        y: parent.height - 34
        spacing: 6
        Repeater {
            model: ["Earlier", "Later", "Duplicate", "Remove"]
            Cap {
                required property int index
                required property string modelData
                width: index < 2 ? (track.editor.sequence ? 42 : 89) : 82
                height: 34
                text: modelData
                symbol: index < 2 && track.editor.sequence ? (index === 0 ? "↑" : "↓") : ""
                hint: [ "Move the selection up one row.", "Move the selection down one row.",
                    "Insert a copy after the selected rows.", "Delete the selected rows." ][index]
                objectName: "macro" + modelData
                enabled: track.editor.selectedCount > 0 && (index === 0 ? track.canShift(-1) :
                    index === 1 ? track.canShift(1) : index === 2 ? track.editor.chosenCost <= track.editor.remainingSteps : true)
                onClicked: track.command(modelData.toLowerCase())
            }
        }
        Choice {
            objectName: "macroMove"
            width: 88
            height: 34
            visible: track.editor.sequence
            enabled: track.editor.selectedCount > 0
            current: -1
            text: "Move to  ▾"
            hint: "Move selected steps to the end of another section."
            labels: track.editor.sections.filter((s, i) => i !== track.editor.lane)
            onChosen: i => track.editor.changeStep("move", track.editor.sections.indexOf(labels[i]))
        }
        Cap {
            id: edit
            width: 78
            height: 34
            text: "Edit  ▾"
            objectName: "macroEdit"
            enabled: menu.hasActions
            latched: menu.visible
            hint: enabled ? "Cut, copy, paste or select steps in this macro." : "Add or record a step to begin editing."
            onClicked: menu.show(parent.width, parent.y)
        }
    }

    CommandMenu {
        id: menu
        prefix: "macroMenu_"
        // Keep the menu and every hit target fixed from the first press.
        // Selection changes only enable controls, never rebuild the list.
        entries: [
            ["edit", "Edit text", "F2"],
            ["copy", "Copy", "Ctrl+C"],
            ["cut", "Cut", "Ctrl+X"],
            ["paste", "Paste at end", "Ctrl+V"],
            ["after", "Paste after selection", ""],
            ["all", "Select all", "Ctrl+A"],
            ["redo", "Redo", "Ctrl+Shift+Z"]
        ]
        blockedReason: action => {
            switch (action) {
            case "edit": return track.editor.editableStep ? "" : "Select a text or launch step to edit."
            case "paste": return track.editor.pasteBlock;
            case "after": return track.editor.pasteBlock ||
                (track.editor.selected < 0 ? "Select a step in this section to paste after it." : "");
            case "all": return track.editor.count ? "" : "Add or record a step first."
            case "redo": return track.editor.redos.length ? "" : "No changes to redo."
            default: return track.editor.selectedCount ? "" : "Select one or more steps first."
            }
        }
        readonly property string editorKey: track.editor.launchStep ? "launch" : "text"
        nameFor: command => command === "edit" ? editorKey : command
        labelFor: entry => entry[0] !== "edit" ? entry[1] :
            track.editor.editableStep ? "Edit " + editorKey : "Edit step"
        function show(px, py) {
            if (!hasActions)
                return;
            x = Math.min(track.width - width, px);
            y = py >= height + 3 ? py - height - 3 : Math.min(py, track.height + 88 - height);
            open();
        }
        onClosed: if (track.editor.editing && track.editor.visible) track.focusList()
        onChosen: action => track.command(action)
    }
}

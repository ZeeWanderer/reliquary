pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Dialogs as Native

LightingWindow {
    id: panel
    objectName: "samplerWindow"
    field: "sampler"
    label: "Screen sampler"
    property var saved: session.profile.values.sampler
    property var draft: saved
    property int selected: 1
    property var undo: []
    property var redo: []
    property int variant: 0
    property var picture: ({})
    dirty: visible && (!host.sameObject(draft, saved)
        || (name.activeFocus && !!name.text.trim() && name.text.trim() !== regions[slot].name))
    readonly property bool ready: visible && !pending && !chooseFile.visible && !area.drag && !stroke
    readonly property var regions: draft.regions
    readonly property int slot: Math.max(0, regions.findIndex(r => r.id === selected))
    readonly property var sampled: area.drag ? {keys: draft.keys, regions: regions.map(r => r.id === selected ? area.drag : r)} : draft
    readonly property var colors: picture.pixels ? host.samplerColors(sampled, picture.pixels, session.edits.screenBoost) : ({})
    readonly property bool playing: false
    property var stroke: null
    property var visited: []
    property bool erase: false
    readonly property var assignments: stroke ?? draft.keys
    readonly property var selection: Object.keys(assignments).filter(k => assignments[k] === selected)
    readonly property var lamps: {
        const values = {};
        const palette = session.resolved;
        for (const k of session.lamps) {
            const field = "k:" + k.code;
            values[k.code] = palette.painted[field] ? palette.colors[field] : colors[assignments[k.code]] ?? palette.background;
        }
        return values;
    }

    function snapshot() { return {layout: draft, id: selected}; }
    function restore(state) {
        issue = "";
        draft = state.layout;
        selected = state.id;
        name.text = regions[slot].name;
        list.positionViewAtIndex(slot, ListView.Contain);
    }
    function commit(layout, id = selected) {
        if (host.sameObject(draft, layout)) return;
        undo = undo.slice(-31).concat(snapshot());
        redo = [];
        restore({layout, id});
    }
    function history(forward) {
        const entries = forward ? redo : undo;
        if (!entries.length) return;
        if (forward) {
            undo = undo.concat(snapshot());
            redo = redo.slice(0, -1);
        } else {
            redo = redo.concat(snapshot());
            undo = undo.slice(0, -1);
        }
        restore(entries[entries.length - 1]);
    }
    function select(id) {
        area.forceActiveFocus();
        selected = id;
        name.text = regions[slot].name;
        list.positionViewAtIndex(slot, ListView.Contain);
    }
    function patch(region) {
        commit({regions: regions.map(r => r.id === region.id ? region : r), keys: draft.keys});
    }
    function rename() {
        const title = name.text.trim();
        if (title && title !== regions[slot].name)
            patch(Object.assign({}, regions[slot], {name: title}));
        name.text = regions[slot].name;
    }
    function add() {
        if (regions.length >= 16) return;
        let id = 1;
        while (regions.some(r => r.id === id)) ++id;
        commit({regions: regions.concat({id, name: "Region " + id, x: 40, y: 40, w: 20, h: 20}), keys: draft.keys}, id);
        area.forceActiveFocus();
    }
    function unlink(remove) {
        if (remove && regions.length === 1) return;
        const keys = Object.assign({}, draft.keys);
        for (const code of selection) delete keys[code];
        const next = remove ? regions.filter(r => r.id !== selected) : regions;
        commit({keys, regions: next}, next[Math.min(next.length - 1, slot)].id);
    }
    function beginStroke(right) {
        area.forceActiveFocus();
        erase = right;
        visited = [];
        stroke = draft.keys;
    }
    function touchKey(code) {
        if (!stroke || visited.includes(code)) return;
        visited.push(code);
        const next = Object.assign({}, stroke);
        if (erase || next[code] === selected)
            delete next[code];
        else
            next[code] = selected;
        stroke = next;
    }
    function endStroke() {
        if (stroke) commit({regions, keys: stroke});
        stroke = null;
    }
    property int pictureTicket: -1
    property bool capturing: false
    property bool fromScreen: false
    property string pictureMessage: ""
    property bool pictureFailed: false
    readonly property bool canCapture: !host.demo && host.connected && !!host.output.unlocked && !retired
        && host.devices.some(device => device.uid === session.unit)
    onCanCaptureChanged: {
        if (canCapture) return;
        if (capturing) cancelPicture();
        if (fromScreen) {
            picture = {};
            fromScreen = false;
            if (visible && pictureTicket < 0) refresh("");
        }
    }
    Connections {
        target: panel.host
        function onPictureStatus(ticket, message, failed) {
            if (!panel.visible || ticket !== panel.pictureTicket || !panel.capturing) return;
            if (failed) panel.cancelPicture();
            panel.pictureMessage = message;
            panel.pictureFailed = failed;
        }
        function onPictureReady(ticket, next) {
            if (!panel.visible || ticket !== panel.pictureTicket) return;
            const screen = panel.capturing;
            panel.pictureTicket = -1;
            panel.capturing = false;
            if (screen && !panel.canCapture) return;
            panel.pictureFailed = !next.image;
            if (!next.image) {
                panel.pictureMessage = screen ? "Could not load the snapshot. Try again."
                    : "Choose a local PNG or JPEG up to 32 MB and 32 megapixels.";
                return;
            }
            panel.pictureMessage = "";
            panel.fromScreen = screen;
            panel.picture = next;
        }
    }
    function cancelPicture() {
        if (pictureTicket > 0) host.cancelPicture(pictureTicket);
        pictureTicket = -1;
        capturing = false;
        pictureFailed = false;
        pictureMessage = "";
    }
    function refresh(url) {
        cancelPicture();
        pictureTicket = host.requestPicture(url, variant);
        if (url) pictureMessage = "Loading picture…";
    }
    function capture() {
        cancelPicture();
        if (!canCapture) return;
        pictureTicket = host.requestStill();
        capturing = pictureTicket > 0;
        pictureMessage = capturing ? "Choose a monitor in Plasma" : "Snapshot unavailable";
    }
    onBeforeReview: {
        if (chooseFile.visible) chooseFile.close();
        if (capturing) cancelPicture();
        area.drag = null;
        stroke = null;
        rename();
    }
    function apply() {
        rename();
        if (!applyField(draft)) return;
        saved = draft;
        leave("apply");
    }
    onStartDraft: {
        pending = "";
        variant = 0;
        refresh("");
        saved = session.edits.sampler;
        const valid = host.validSampler(saved);
        const start = valid ? saved : session.profile.values.sampler;
        restore({layout: start, id: start.regions[0].id});
        if (!valid) issue = "Invalid regions. Apply the defaults or cancel to keep the original.";
    }
    onReleaseDraft: {
        cancelPicture();
        fromScreen = false;
        area.drag = null;
        picture = {};
        undo = [];
        redo = [];
        stroke = null;
    }
    Shortcut {
        enabled: panel.visible && !chooseFile.visible
        sequence: "Escape"
        onActivated: {
            if (panel.pending) panel.pending = "";
            else if (panel.capturing) panel.cancelPicture();
            else if (area.drag) area.drag = null;
            else if (panel.stroke) panel.stroke = null;
            else panel.ask("cancel");
        }
    }
    Shortcut { enabled: panel.ready && !name.activeFocus; sequence: "Ctrl+Z"; onActivated: panel.history(false) }
    Shortcut { enabled: panel.ready && !name.activeFocus; sequence: "Ctrl+Shift+Z"; onActivated: panel.history(true) }
    Shortcut {
        enabled: panel.ready && !name.activeFocus && panel.regions.length > 1
        sequences: ["Delete", "Backspace"]
        autoRepeat: false
        onActivated: panel.unlink(true)
    }
    Native.FileDialog {
        id: chooseFile
        objectName: "samplerPictureDialog"
        title: "Choose a reference picture"
        nameFilters: ["Pictures (*.png *.jpg *.jpeg *.PNG *.JPG *.JPEG)"]
        onAccepted: panel.refresh(selectedFile)
    }

    Item {
        parent: panel.workArea
        anchors.fill: parent
        Item {
            anchors.fill: parent
            enabled: !panel.pending
            Ink {
                width: parent.width - 523
                height: 37
                font.pixelSize: 17
                display: true
                text: (panel.dirty ? "● " : "") + (panel.session.lockOwner(panel.field) ? "Locked to " : "Profile  /  ") + panel.owner
                Help { text: panel.owner + "\n" + panel.session.sourceHint(panel.field) }
            }
            Row {
                anchors.right: parent.right
                spacing: 6
                Cap {
                    objectName: "resetSampler"
                    text: "Restore defaults"
                    width: 144
                    height: 37
                    hint: "Restore the five keyboard regions and their original keys. Undo to go back."
                    onClicked: panel.commit(panel.session.profile.values.sampler, 1)
                }
                Cap {
                    objectName: "undoSampler"
                    text: "Undo"
                    width: 76
                    height: 37
                    enabled: panel.undo.length > 0
                    hint: "Undo the last change to the draft. Ctrl+Z."
                    onClicked: panel.history(false)
                }
                Cap {
                    objectName: "redoSampler"
                    text: "Redo"
                    width: 76
                    height: 37
                    enabled: panel.redo.length > 0
                    hint: "Redo the last undone change. Ctrl+Shift+Z."
                    onClicked: panel.history(true)
                }
                Cap {
                    objectName: "cancelSampler"
                    text: "Cancel"
                    width: 92
                    height: 37
                    onClicked: panel.ask("cancel")
                }
                Cap {
                    objectName: "applySampler"
                    text: "Apply"
                    width: 100
                    height: 37
                    orange: true
                    hint: "Save the regions and key assignments. Sharing is a separate step."
                    onClicked: panel.apply()
                }
            }
            Well {
                id: pictureWell
                y: 46
                width: Math.round(430 + Math.max(0, parent.width - 920) * .65)
                height: 248 + Math.round(Math.max(0, parent.height - 535) * .55)
                base: "#11191e"
                SampleArea {
                    id: area
                    anchors.centerIn: parent
                    readonly property real aspect: panel.picture.aspect || 16 / 9
                    width: Math.max(1, Math.min(parent.width - 14, (parent.height - 14) * aspect))
                    height: Math.max(1, Math.min(parent.height - 14, (parent.width - 14) / aspect))
                    linked: list.pointed?.entry.id ?? panel.activeFocusItem?.entry?.id ?? 0
                    regions: panel.regions
                    selected: panel.selected
                    picture: panel.picture.image ?? ""
                    onChoose: id => panel.select(id)
                    onEdited: region => panel.patch(region)
                }
            }
            Well {
                x: pictureWell.width + 11
                y: pictureWell.y
                width: parent.width - x
                height: pictureWell.height
                Ink { x: 13; height: 36; stamp: true; text: "Regions   /   " + panel.regions.length }
                ListView {
                    id: list
                    objectName: "regionList"
                    property Item pointed: null
                    x: 10
                    y: 37
                    width: parent.width - 235
                    height: parent.height - 48
                    clip: true
                    interactive: false
                    model: panel.regions.length
                    delegate: Cap {
                        id: row
                        required property int index
                        readonly property var entry: panel.regions[index] ?? panel.regions[0]
                        readonly property int count: Object.values(panel.assignments).filter(n => n === entry.id).length
                        objectName: "sampleRow_" + entry.id
                        width: list.width - rail.gutter
                        height: 40
                        latched: panel.selected === entry.id
                        onHoveredChanged: {
                            if (hovered) list.pointed = row;
                            else if (list.pointed === row) list.pointed = null;
                        }
                        text: entry.name
                        hint: text + " · " + count + " keys · " + (panel.colors[entry.id] ?? "").toUpperCase()
                        onClicked: panel.select(entry.id)
                        contentItem: Item {
                            Rectangle {
                                x: 7
                                anchors.verticalCenter: parent.verticalCenter
                                width: 19
                                height: 19
                                radius: 4
                                border.width: area.hoveredId === row.entry.id ? 2 : 1
                                border.color: border.width === 2 ? "#86f6da" : "#9110181b"
                                color: panel.colors[row.entry.id] ?? "#111719"
                            }
                            Ink {
                                x: 34
                                height: parent.height
                                width: parent.width - 75
                                text: (row.index + 1) + "   " + row.text
                                color: row.ink
                            }
                            Ink {
                                anchors.right: parent.right
                                anchors.rightMargin: 11
                                height: parent.height
                                text: row.count
                                font.pixelSize: 13
                                color: row.ink
                            }
                        }
                    }
                }
                ListScroll { id: rail; view: list }
                Column {
                    anchors.right: parent.right
                    anchors.rightMargin: 13
                    anchors.verticalCenter: parent.verticalCenter
                    width: 198
                    spacing: 6
                    Ink { height: 31; stamp: true; text: "Name" }
                    C.TextField {
                        id: name
                        objectName: "sampleName"
                        width: parent.width
                        height: 38
                        font.family: "Lato"
                        font.pixelSize: 15
                        maximumLength: 28
                        leftPadding: 10
                        selectByMouse: true
                        color: "#bcf4e6"
                        background: Well { radius: 5; base: "#112529" }
                        onEditingFinished: panel.rename()
                        onAccepted: area.forceActiveFocus()
                        Help { text: "Name the selected region. Press Enter to finish." }
                    }
                    Ink {
                        height: 52
                        display: true
                        font.pixelSize: 14
                        text: "X " + area.preview.x + "%   Y " + area.preview.y + "%\nW " + area.preview.w + "%   H " + area.preview.h + "%"
                    }
                    Cap {
                        objectName: "addRegion"
                        text: "Add region"
                        height: 43
                        width: parent.width
                        enabled: panel.regions.length < 16
                        hint: "Add a centered region. Use up to sixteen."
                        onClicked: panel.add()
                    }
                    Cap {
                        objectName: "deleteRegion"
                        text: "Delete region"
                        height: 43
                        width: parent.width
                        enabled: panel.regions.length > 1
                        hint: panel.regions.length > 1
                            ? "Remove the region and return its keys to the background (Delete or Backspace)."
                            : "Keep at least one region."
                        onClicked: panel.unlink(true)
                    }
                }
            }
            Board {
                x: 16 + Math.round((instructions.x - 27 - width) / 2)
                y: Math.round(instructions.y + (instructions.height - height) / 2)
                width: Math.max(240, Math.min(instructions.x - 27, (instructions.height - 50) * 18.4 / 6.35 + 32))
                session: panel.session
                brightness: 100
                mode: "off"
                accent: "#ffffff"
                wave: -1
                decay: 0
                draftEditor: panel
                gameColors: panel.lamps
            }
            Well {
                id: instructions
                anchors.right: parent.right
                anchors.rightMargin: 16
                y: pictureWell.y + pictureWell.height + 9
                width: Math.max(371, Math.round(parent.width * .38))
                height: parent.height - y - 16
                Row {
                    x: 12
                    y: 12
                    spacing: 7
                    Cap {
                        objectName: "refreshSampler"
                        text: "Next sample"
                        width: Math.floor((instructions.width - 38) / 3)
                        size: 13
                        height: 37
                        hint: "Try a different sample picture. No monitor access is needed."
                        onClicked: { ++panel.variant; panel.refresh(""); }
                    }
                    Cap {
                        objectName: "referenceSampler"
                        text: "Open picture…"
                        width: Math.floor((instructions.width - 38) / 3)
                        size: 13
                        height: 37
                        hint: "Preview with a local PNG or JPEG. The picture stays out of the profile."
                        onClicked: { panel.cancelPicture(); chooseFile.open(); }
                    }
                    Cap {
                        objectName: "captureSampler"
                        text: panel.capturing ? "Cancel" : "Snapshot…"
                        width: Math.floor((instructions.width - 38) / 3)
                        size: 13
                        height: 37
                        enabled: panel.canCapture
                        latched: panel.capturing
                        hint: panel.capturing ? "Cancel this snapshot. Escape."
                            : panel.host.demo ? "Monitor access is disabled in the demo."
                            : !panel.canCapture ? "Snapshots need a connected, unlocked session."
                            : "Choose a monitor for one picture in this window. Live lighting stays unchanged."
                        onClicked: panel.capturing ? panel.cancelPicture() : panel.capture()
                    }
                }
                Ink {
                    x: 15
                    y: 58
                    width: parent.width - 30
                    height: parent.height - 120
                    font.pixelSize: 14
                    wrapMode: Text.WordWrap
                    text: panel.issue || panel.pictureMessage ||
                          (panel.fromScreen ? "Snapshot · Only in this window\n" : "") +
                          "Drag regions or their edges. Arrows move, Shift + arrows resize.\n" +
                          "Click keys to link or unlink. Fixed colors stay on top."
                    color: panel.issue || panel.pictureFailed ? "#ffb783" : "#d0d8db"
                }
                Cap {
                    x: 12
                    y: parent.height - 54
                    width: parent.width - 24
                    height: 41
                    objectName: "unlinkRegion"
                    enabled: panel.selection.length > 0
                    text: "Unlink keys   ·   " + panel.selection.length
                    hint: "Return all keys in the selected region to the background."
                    onClicked: panel.unlink(false)
                }
            }
        }
        Well {
            visible: !!panel.pending
            width: 426
            height: 119
            anchors.centerIn: parent
            base: "#16252d"
            Ink { x: 17; y: 15; text: "Discard unsaved region changes?"; font.pixelSize: 17 }
            Row {
                x: 16
                y: 55
                spacing: 8
                Cap { objectName: "keepSampler"; text: "Keep editing"; width: 193; onClicked: panel.pending = "" }
                Cap { objectName: "discardSampler"; text: "Discard"; width: 193; onClicked: panel.leave(panel.pending) }
            }
        }
    }
}

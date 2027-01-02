pragma ComponentBehavior: Bound
import QtQuick
import "Keys.js" as Legends

Item {
    id: panel
    required property Session session
    signal presets()
    readonly property var host: session.host
    readonly property var unit: session.selectedDevice
    readonly property string uid: unit.uid
    readonly property var outputReport: host.output
    readonly property bool live: unit.online ? !!outputReport[uid + "/gameMode"] : !!unit.savedAccess?.gameMode
    readonly property bool ready: !host.demo && host.connected && !!outputReport.supportsGameMode
    readonly property bool online: ready && !!unit.identified && unit.online
    readonly property bool busy: !!outputReport[uid + "/checking"]
    readonly property string owner: session.lockOwner("block:") || session.profile.title
    readonly property var unavailable: (outputReport[uid + "/unavailable"] ?? "").split(",")
    readonly property var editable: session.lamps.filter(k => k.block === "editable").map(k => k.code)
    readonly property var blocked: editable.filter(code => !!session.edits["block:" + code])
    readonly property string editBlock: session.saved ? "" : "Check the profile before editing blocks."
    readonly property bool custom: editable.some(code => ("block:" + code) in session.local)
    readonly property string mapError: outputReport[uid + "/modeError"] || ""
    readonly property string readError: outputReport[uid + "/checkError"] || ""
    readonly property bool syncingHere: !session.defaults && (session.activeEdit || !!session.lockOwner("block:"))
    readonly property bool observed: !!outputReport[uid + "/checked"] && !readError
    readonly property bool awake: !outputReport.supportsModeWatch || !!outputReport.unlocked
    readonly property string startBlock: host.demo ? "Sample devices only preview changes."
        : session.permissionBlock || (!online ? "Connect this keyboard first."
        : !syncingHere ? "Open the active profile or pin this one to sync its blocks."
        : !awake || busy || !observed ? "Refresh the switch and available keys before syncing."
        : blocked.some(code => unavailable.includes(code)) ? "Remove blocks on unavailable keys first." : "")
    readonly property bool canStart: !startBlock && session.saved && !live
    required property bool presented
    signal done()
    property string review: ""
    readonly property bool confirm: review !== ""
    readonly property string destination: JSON.stringify([origin, unit.instance, unit.link,
        session.host.active, blocked, outputReport[uid + "/unavailable"]])
    onDestinationChanged: review = ""
    onCanStartChanged: review = ""
    onPresentedChanged: if (!presented) review = ""

    // Preserve explicit allows and pins, even when a value equals Defaults.
    readonly property var localBlocks: {
        const fields = {};
        for (const code of editable) {
            const field = "block:" + code;
            if (field in session.local) fields[field] = session.local[field];
        }
        return fields;
    }
    property var opening: ({})
    readonly property string origin: session.settingDestination("block:A")
    onOriginChanged: Qt.callLater(saveOpening)
    function saveOpening() { opening = localBlocks; }
    function enter() {
        saveOpening();
        backKey.forceActiveFocus(Qt.OtherFocusReason);
    }
    function restore() {
        const next = Object.assign({}, session.overrides);
        for (const key of editable) {
            const field = "block:" + key, id = uid + "/" + field;
            if (field in opening) next[id] = opening[field];
            else delete next[id];
        }
        session.replace(next);
    }
    function back() {
        if (!confirm) {
            done();
            return;
        }
        review = "";
        sync.restoreFocus();
    }
    function focusPresets() { sets.restoreFocus(); }

    property string cursor: ""
    readonly property var navigable: editable.filter(code => !unavailable.includes(code) || blocked.includes(code))
    readonly property string tabKey: navigable.includes(cursor) ? cursor : navigable[0] || ""
    function navigate(button, event) {
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return false;
        if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace) {
            if (button.own && !event.isAutoRepeat) session.change(button.blockField, undefined);
            return true;
        }
        const dx = event.key === Qt.Key_Left ? -1 : event.key === Qt.Key_Right ? 1 : 0;
        const dy = event.key === Qt.Key_Up ? -1 : event.key === Qt.Key_Down ? 1 : 0;
        if (!dx && !dy) return false;
        // Use the actual outlines so tall Enter, wide modifiers and the
        // upper media row follow the drawing instead of the HID order.
        let best = null, distance = Infinity;
        for (const code of navigable) {
            const key = board.caps[code];
            if (!key || key === button) continue;
            const x = key.x - button.x + (key.width - button.width) / 2;
            const y = key.y - button.y + (key.height - button.height) / 2;
            const forward = x * dx + y * dy;
            if (forward < board.unit * .45) continue;
            const side = Math.abs(dx ? y : x);
            const span = dx ? key.height + button.height : key.width + button.width;
            const cost = forward + side + (2 * side >= span ? board.unit * 2 : 0);
            if (cost < distance) { distance = cost; best = key; }
        }
        if (best) best.forceActiveFocus(Qt.TabFocusReason);
        return true;
    }
    function description(key) {
        if (confirm) return "Finish the sync review before editing blocks.";
        if (editBlock) return editBlock;
        if (key.block === "fixed")
            return (key.code === "LGUI" ? "Super" : "Menu") + " · Always blocked in Game Mode.";
        if (key.block === "reserved")
            return "Fn stays available. Fn + Game Mode locks or unlocks the switch.";
        const field = "block:" + key.code;
        const own = field in session.local;
        const denied = !!session.edits[field];
        const name = Legends.title(key.code);
        if (unavailable.includes(key.code))
            return name + " is unavailable on this keyboard." + (denied ? " Click to remove the block." : "");
        return name + " · " + (denied ? "Blocked" : "Allowed") + " · " + session.source(field)
            + "\nClick to " + (denied ? "allow." : "block.") + (own ? " Right-click to clear this change." : "");
    }
    function snapshot() {
        const fields = {};
        for (const key of blocked)
            fields[key] = true;
        return fields;
    }
    // Compare each key separately. An explicit allow can override a shared
    // block without making an independent copy of every other key.
    function applyBlocks(fields) {
        const next = Object.assign({}, session.overrides);
        for (const key of editable) {
            const name = "block:" + key, id = uid + "/" + name;
            if (!fields || !!fields[key] === session.inherited(name))
                delete next[id];
            else
                next[id] = !!fields[key];
        }
        return host.sameObject(next, session.overrides) || session.replace(next);
    }
    function switchState() {
        if (host.demo) return "Sample keyboard";
        if (!unit.online) return "Offline";
        if (!ready) return "Restart Crosspoint";
        if (!unit.identified) return "Unknown keyboard";
        if (!awake) return "Waiting for Plasma";
        if (busy) return "Checking…";
        const when = outputReport[uid + "/checked"];
        return when ? "Switch " + outputReport[uid + "/switch"] + (outputReport[uid + "/switchLocked"] ? " · Locked" : "") + "   " + when
                    : "Switch not checked";
    }
    function status() {
        if (confirm)
            return "Replace the keyboard’s list? The old list can’t be restored. Sync follows the active profile across launches. Stopping leaves the last list in place.";
        if (host.error || !session.saved) return host.error || "Profile unavailable";
        if (!host.demo && !unit.online) return live ? "Offline · Stop sync to forget this keyboard." : "Offline · Editing the profile only";
        if (mapError) return "Sync stopped · " + mapError;
        if (readError && !busy) return "Switch · " + readError + (live && outputReport[uid + "/modeProfile"] ? "   /   Last acknowledged · " + outputReport[uid + "/modeProfile"] : "");
        if (live) {
            const name = outputReport[uid + "/modeProfile"];
            return name ? "Last acknowledged · " + name + (syncingHere ? "    /    Stop sync keeps the last list." : "    /    Editing another profile.")
                        : "Waiting for the keyboard to acknowledge the block list…";
        }
        if (!host.demo && !syncingHere) return "Editing only · Open the active profile or pin this one to sync its blocks.";
        if (blocked.some(code => unavailable.includes(code))) return "Remove the blocks on unavailable keys before syncing.";
        return "Select a key to block or allow it. Right-click to restore its default.   /   Arrows move · Space toggles · Delete restores";
    }
    readonly property var listed: editable.filter(code => blocked.includes(code) || ("block:" + code) in session.local)
    readonly property bool wide: width >= 1280 && height >= 540
    Item {
        id: deck
        anchors.centerIn: parent
        width: Math.min(parent.width, panel.wide ? 1540 : 1210)
        height: Math.min(parent.height, 620)
        Cap {
            id: backKey
            objectName: "closeGameMode"
            text: panel.unit.online ? "‹  Keys" : "‹  Back"
            width: 94
            height: 38
            hint: "Return to the keyboard controls."
            onClicked: panel.done()
        }
        Ink {
            x: 110
            height: 38
            text: "Game Mode"
            display: true
            font.pixelSize: 20
        }
        Ink {
            x: 240
            height: 38
            width: readout.x - x - 12
            text: panel.session.lockOwner("block:") ? "Shared from " + panel.owner : panel.owner
            font.pixelSize: 17
            Help { text: panel.owner }
        }
        Well {
            id: readout
            anchors.right: check.left
            anchors.rightMargin: 8
            height: 38
            width: 284
            base: "#122126"
            Ink {
                objectName: "switchReading"
                anchors.fill: parent
                horizontalAlignment: Text.AlignHCenter
                display: true
                font.pixelSize: 14
                text: panel.readError ? "Switch unavailable" : panel.switchState()
                color: panel.readError ? "#ffbe87" : "#94eed8"
            }
            Help { text: panel.readError || "Last physical switch reading. Fn + Game Mode locks or unlocks it. Sync changes the block list independently." }
        }
        Cap {
            id: check
            objectName: "checkGameMode"
            anchors.right: parent.right
            width: 112
            height: 38
            text: "Refresh"
            enabled: panel.online && panel.awake && !panel.busy && !panel.confirm
            showHint: !panel.confirm
            hint: panel.host.demo ? "The sample switch cannot report a physical reading."
                : !panel.online ? "Connect the keyboard and tray to read the switch."
                : !panel.awake ? "Unlock the screen to check the keyboard."
                : panel.busy ? "Checking the keyboard…" : panel.readError || "Read the switch and available keys. This leaves your blocks unchanged."
            onClicked: panel.host.perform(panel.uid, "checkGameMode")
        }
        Item {
            id: layout
            y: 46
            height: deck.height - 46 - 103
            width: deck.width - (panel.wide ? summary.width + 22 : 0)
            Board {
                id: board
                objectName: "blockBoard"
                anchors.horizontalCenter: parent.horizontalCenter
                y: Math.round((parent.height - 30 - height) / 2)
                width: Math.floor(Math.min(parent.width, 1150, (parent.height - 80) * 18.4 / 6.35 + 32))
                blockEditor: panel
                session: panel.session
                accent: "#ffad58"
                mode: "off"
                wave: -1
                decay: 0
                brightness: 100
                enabled: !panel.confirm && panel.session.saved
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                height: 28
                spacing: 24
                Ink {
                    height: parent.height
                    color: "#ff936a"
                    text: panel.blocked.length + " extra blocked"
                }
                Ink { height: parent.height; color: "#ffcd78"; text: "▨  Always blocked" }
                Ink { height: parent.height; color: "#ffad58"; text: "●  Custom" }
                Ink { height: parent.height; color: "#bdc6cb"; text: "●  Inherited" }
                Ink { height: parent.height; color: "#a3adb5"; text: "Dim  /  Unavailable" }
            }
        }
        Well {
            id: summary
            visible: panel.wide
            enabled: !panel.confirm && panel.session.saved
            width: Math.min(344, Math.floor(deck.width * .23))
            anchors.right: parent.right
            y: layout.y
            height: layout.height
            Ink {
                x: 16
                height: 44
                stamp: true
                text: "Additional keys"
            }
            Ink {
                x: 16
                y: 50
                width: parent.width - 32
                wrapMode: Text.WordWrap
                visible: panel.listed.length === 0
                text: "Only the keyboard’s fixed blocks apply."
            }
            ListView {
                id: details
                objectName: "blockedList"
                x: 12
                y: 44
                width: parent.width - 24
                height: parent.height - 56
                model: panel.wide ? panel.listed : []
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 4
                delegate: Rectangle {
                    id: entry
                    required property string modelData
                    readonly property string field: "block:" + modelData
                    readonly property bool own: field in panel.session.local
                    width: details.width - scroll.gutter
                    height: 56
                    radius: 5
                    color: "#232e34"
                    Ink {
                        x: 10
                        y: 6
                        width: parent.width - 112
                        text: Legends.title(entry.modelData)
                        Help { text: Legends.title(entry.modelData) + " · " + panel.session.source(entry.field) }
                    }
                    Ink {
                        x: 10
                        y: 28
                        width: parent.width - 108
                        font.pixelSize: 13
                        text: panel.unavailable.includes(entry.modelData) ? "Unavailable"
                            : (panel.blocked.includes(entry.modelData) ? "Blocked" : "Allowed")
                                + (entry.own ? " · Custom" : " · Inherited")
                        color: entry.own ? "#ffbf88" : "#bdc6cb"
                    }
                    Cap {
                        objectName: "clearBlock_" + entry.modelData
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        width: 86
                        height: 34
                        text: entry.own ? "Restore" : "Allow"
                        hint: (entry.own ? "Clear the change to " : "Override the inherited block on ") + Legends.title(entry.modelData) + "."
                        onClicked: panel.session.change(entry.field, entry.own ? undefined : false)
                    }
                }
            }
            ListScroll { id: scroll; view: details }
        }
        Well {
            anchors.bottom: actions.top
            anchors.bottomMargin: 8
            width: parent.width
            height: 48
            base: "#142025"
            Ink {
                x: 14
                width: parent.width - 28 - (panel.confirm ? reviewActions.width + 8 : 0)
                height: parent.height
                text: panel.status()
                wrapMode: Text.Wrap
                maximumLineCount: 2
                font.pixelSize: 14
                color: panel.mapError || panel.readError || panel.confirm ? "#ffbe87" : "#beeee1"
            }
            Row {
                id: reviewActions
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                visible: panel.confirm
                Cap {
                    id: cancel
                    objectName: "cancelGameMode"
                    text: "Cancel"
                    width: 88
                    height: 40
                    ivory: true
                    onClicked: panel.back()
                }
                Cap {
                    objectName: "confirmGameMode"
                    enabled: panel.confirm && panel.canStart && panel.presented && panel.review === panel.destination
                    width: 175
                    height: 40
                    text: "Replace and sync"
                    orange: true
                    hint: "Replace the keyboard’s previous block list and keep it in sync with the active profile."
                    onClicked: {
                        if (enabled && panel.host.keyboardMode(panel.uid, "gameMode"))
                            panel.review = "";
                    }
                }
            }
            Help { text: panel.confirm ? "" : panel.mapError || "Super, Menu, LIGHTSPEED, Bluetooth and brightness are always blocked. Fn stays available." }
        }
        Item {
            id: actions
            anchors.bottom: parent.bottom
            width: parent.width
            height: 40
            Row {
                spacing: 8
                enabled: !panel.confirm
                Cap {
                    id: sets
                    objectName: "blockPresets"
                    showHint: !panel.confirm
                    text: "Presets…"
                    width: 107
                    height: 40
                    hint: "Save a named copy of the current blocks or apply a copy to " + panel.owner + "."
                    onClicked: panel.presets()
                }
                Cap {
                    objectName: "blockFactory"
                    text: "Fixed only"
                    enabled: panel.blocked.length > 0 && panel.session.saved
                    width: 106
                    height: 40
                    showHint: !panel.confirm
                    hint: panel.editBlock || (enabled ? "Keep only the fixed blocks. Override extra blocks in Defaults."
                        : "Only the fixed keys are blocked.")
                    onClicked: panel.applyBlocks({})
                }
                Cap {
                    objectName: "inheritBlocks"
                    text: panel.session.defaults ? "Reset changes" : "Use Defaults"
                    width: 128
                    height: 40
                    enabled: panel.custom && panel.session.saved
                    showHint: !panel.confirm
                    hint: panel.editBlock || (enabled ? "Remove all Game Mode changes from " + panel.owner + ". Keep every other setting."
                        : "No Game Mode changes in " + panel.owner + ".")
                    onClicked: panel.applyBlocks(null)
                }
                Cap {
                    objectName: "restoreBlocks"
                    text: "Revert"
                    width: 84
                    height: 40
                    enabled: panel.session.saved && !panel.host.sameObject(panel.opening, panel.localBlocks)
                    showHint: !panel.confirm
                    hint: panel.editBlock || (enabled ? "Restore the choices from when you opened Game Mode."
                        : "The blocks match the opening settings.")
                    onClicked: panel.restore()
                }
                Cap {
                    objectName: "undoBlocks"
                    text: "Undo"
                    width: 80
                    height: 40
                    enabled: panel.session.saved && panel.session.canUndoPanel(panel.owner, panel.uid + "/block:")
                    showHint: !panel.confirm
                    hint: panel.editBlock || (enabled ? "Undo the last block edit or preset."
                        : panel.session.lastEdit ? "The last edit affects other settings."
                        : panel.session.undoHint)
                    onClicked: panel.session.undo()
                }
            }
            Cap {
                objectName: "retryGameMode"
                anchors.right: sync.left
                anchors.rightMargin: 8
                visible: panel.live && panel.unit.online && !panel.confirm
                width: 98
                height: 40
                enabled: !panel.busy && panel.online && panel.session.saved && panel.awake
                text: panel.mapError ? "Retry" : "Resend"
                hint: "Replace the list again with the active profile’s blocks."
                onClicked: panel.host.perform(panel.uid, "retryGameMode")
            }
            Cap {
                id: sync
                objectName: "syncGameMode"
                showHint: !panel.confirm
                anchors.right: parent.right
                width: 158
                height: 40
                enabled: !panel.confirm && (panel.live ? !panel.host.demo && !panel.session.permissionBlock : panel.canStart)
                text: panel.live ? "Stop sync" : "Sync keyboard…"
                latched: panel.live
                hint: panel.live ? panel.session.permissionBlock || "Forget this keyboard’s Game Mode permission. The last list stays on the keyboard."
                    : panel.startBlock || "Review replacing this keyboard’s Game Mode list independently of lighting."
                onClicked: {
                    if (panel.live) panel.host.keyboardMode(panel.uid, "stopGameMode");
                    else if (panel.canStart) {
                        panel.review = panel.destination;
                        cancel.forceActiveFocus(Qt.TabFocusReason);
                    }
                }
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick

FloatingPanel {
    id: panel
    required property Session session
    required property bool presented
    required property bool fnKnown
    readonly property Item helpScope: buttons.menuScope ?? contentItem
    signal invert(Item source)
    signal editMacro()
    signal openLibrary()
    signal openShortcuts()
    readonly property bool playing: !!outputReport[uid + "/playing"]
    readonly property var host: session.host
    readonly property var device: session.selectedDevice
    readonly property string uid: device.uid
    readonly property bool mouse: device.page === 1
    readonly property bool scroll: mouse && session.scrollInput(slot)
    readonly property string slotLabel: session.buttonName(slot)
    readonly property var units: mouse ? session.profile.mouseFields : Array.from({length: 12}, (_, i) => "F" + (i + 1))
    readonly property var outputReport: host.output
    readonly property string fnUsage: !fnKnown ? "Check Fn row to see which actions need Fn."
        : outputReport[uid + "/fnInverted"] ? "Press F1–F12 for secondary actions. Hold Fn for ordinary F keys."
        : "Press F1–F12 for ordinary F keys. Turn on Fn inversion to use assignments."
    readonly property bool remembered: !mouse && !!device.savedAccess?.assignments
    readonly property bool accepted: !mouse && !!outputReport[uid + "/assignments"]
    readonly property bool granted: remembered && accepted
    readonly property bool ready: !host.demo && host.connected && !!outputReport.supportsAssignments
    readonly property bool textAccess: !!uid && outputReport.textOwner === uid
    readonly property bool textBusy: !!outputReport.textOwner && !textAccess
    readonly property bool activeControl: mouse ? !!outputReport[uid + "/software"] : granted
    readonly property string systemIssue: outputReport[uid + "/textError"] || outputReport[uid + "/audioCycleError"] || outputReport[uid + "/shortcutError"] || ""
    readonly property string problem: outputReport[uid + "/actionError"] || ""
    readonly property string status: mouse || granted ? outputReport[uid + "/actionStatus"] || "" : ""
    readonly property string accessBlock: !ready ? "Restart Crosspoint to use assignments."
        : session.permissionBlock || (remembered ? ""
        : accepted ? "Waiting for the tray to release this keyboard."
        : !device.online ? "Reconnect this keyboard to use assignments."
        : !device.assignmentReady ? "This connection cannot control the function row."
        : !session.saved ? "Resolve the profile error first."
        : !session.activeEdit && !session.lockOwner(field) ? "Open the active profile or pin this one to use its assignments."
        : !session.currentOutput ? session.outputWait
        : outputReport.supportsFnWatch && !outputReport.unlocked ? "Unlock the screen to use assignments." : "")
    readonly property string accessStatus: mouse || host.demo ? ""
        : accessIssue || (host.saveFailed ? "Assignment access was not saved. Resolve the save error first."
        : remembered && !device.online ? "Keyboard offline. Stop assignments to forget access."
        : remembered && !accepted ? "Access saved. Waiting for the tray to check this keyboard."
        : !remembered && accepted ? "Access removed. Waiting for the tray to release this keyboard." : "")
    readonly property var mainLayer: units.filter(k => action(k, false) === "layer")
    readonly property string field: key(slot, shifted)
    readonly property string owner: session.lockOwner(field) || session.profile.title
    readonly property int profileIndex: host.titles.indexOf(owner)
    readonly property bool own: field in session.local
    readonly property bool layerKey: shifted && mainLayer.includes(slot)
    readonly property bool nativeSlot: shifted && nativeButton(slot)
    readonly property bool blocked: layerKey || nativeSlot
    // A child editor can outlive this popup. Keep the original identity
    // and labels together. A transport handoff or active game change on
    // its own leaves the editing destination intact.
    property int opening: 0
    function captureDestination() {
        return {opening, uid, deviceName:device.name, profile:session.profile.title,
                owner, lock:session.lockOwner(field), field, slotLabel, shifted};
    }
    function owns(destination) {
        return !!destination && visible && opening === destination.opening &&
            uid === destination.uid && session.profile.title === destination.profile &&
            field === destination.field && owner === destination.owner &&
            session.lockOwner(field) === destination.lock && !blocked && profileIndex >= 0;
    }
    function assignTo(destination, value) {
        if (!owns(destination) || confirm || !session.saved)
            return false;
        assign(value);
        return session.equal(session.edits[destination.field], value);
    }
    property string slot: "F1"
    property bool shifted: false
    readonly property string shareField: mouse ? "sharedButtonShift" : "sharedKeyShift"
    readonly property bool acceptsShift: !!session.edits[shareField]
    readonly property string branch: mouse ? "buttons/" : "groups/assignments/"
    readonly property bool shiftHeld: !!(session.marks(branch + "shifted") & 1)
    property bool sharing: false
    property string accessIssue: ""
    property string accessReview: ""
    readonly property bool permitting: !!accessReview
    // Keep the review specific to the attachment and owner. Routine battery
    // reports replace the device object without changing this destination.
    readonly property string accessTarget: !visible || mouse || !presented || remembered || accessBlock ? ""
        : JSON.stringify([uid, device.instance, device.endpoint, device.link, session.current, owner,
                          session.lockOwner(field), host.active, outputReport.outputProfile])
    onAccessTargetChanged: accessReview = ""
    function cancelAccess() {
        accessReview = "";
        if (accessKey.enabled) accessKey.restoreFocus();
    }
    function saveAccess(start) {
        if (start ? !permitting || accessReview !== accessTarget : !remembered || !!accessBlock)
            return;
        accessReview = "";
        accessIssue = "";
        if (!host.keyboardMode(uid, start ? "assignments" : "stopAssignments"))
            accessIssue = host.error || "Assignment access changed. Check the keyboard and try again.";
    }
    property bool moving: false
    property var cycle: null
    property string cycleIssue: ""
    readonly property bool reviewing: !!cycle
    property string macroIssue: ""
    property var shared: []
    function refreshMacros() {
        shared = Array.from(host.macroChoices(profileIndex)).sort((a, b) => a.title.localeCompare(b.title));
    }
    function currentMacro(value, definition) {
        if (value?.type !== "macroLink" || (definition && host.canLinkMacro(profileIndex, value, definition)))
            return true;
        session.refreshFields();
        macroIssue = "The macro changed or a target is missing. Review it in Shared macros.";
        return false;
    }
    onClosed: shared = []
    readonly property bool confirm: permitting || moving || reviewing || sharing
    function sharingReview() {
        const overrides = units.filter(k => !mainLayer.includes(k) && !nativeButton(k) &&
            action(k, true) && action(k, true) !== "base");
        let detail = overrides.length ? "Overrides on " + overrides.map(k => session.buttonName(k)).join(", ") + "."
                                      : "All controls here follow Primary.";
        if (session.defaults)
            detail = "Other profiles inheriting this setting can use their saved G-Shift actions.";
        else if (session.lockOwner(shareField))
            detail = "This panel is locked across profiles. " + detail;
        return "Accept G-Shift from other devices? " + detail;
    }
    function requestSharing() {
        if (confirm || !session.saved)
            return;
        macroIssue = "";
        if (acceptsShift)
            session.change(shareField, false);
        else
            sharing = true;
    }
    function drop(target, value) {
        if (confirm || !session.saved || !visible || !units.includes(target) || !acceptsInput(target, value))
            return;
        macroIssue = "";
        const row = typeof value === "string" && value.startsWith("macro:") ? shared.find(r => r.action === value) : null;
        if (row)
            value = row.link;
        const definition = row ? row.definition : session.definition(value);
        if (!currentMacro(value, definition))
            return;
        if (!definition || (value !== "shortcuts" && !host.validAction(key(target, shifted), definition)))
            return;
        slot = target;
        if (blocked)
            return;
        assign(value);
    }
    function assignCycle() {
        if (!host.applyCycle(cycle, false)) {
            cycleIssue = host.error || "The assignments changed. Cancel and review them again.";
            return;
        }
        session.rememberEdit(cycle, null, true);
        cycle = null;
    }
    function key(target, second) {
        return second ? "layer:" + target : mouse ? target : "assign:" + target;
    }
    function action(target, second) {
        return session.edits[key(target, second)] ?? "";
    }
    // A passed-through button has already emitted its click when the report
    // arrives. Wheel directions resolve their own layer for each notch.
    function nativeButton(target) {
        return mouse && !session.scrollInput(target) && action(target, false) === "native";
    }
    function acceptsInput(target, value) {
        return !session.scrollInput(target) ||
            (typeof value === "string" && host.validAction(key(target, shifted), value));
    }
    function binding(target) {
        const value = action(target, shifted);
        return value === "base" || (shifted && (mainLayer.includes(target) || nativeButton(target))) ? action(target, false) : value;
    }
    function label(target) { return session.actionLabel(binding(target)); }
    function macro(target) {
        return ["macro", "macroLink"].includes(binding(target)?.type);
    }
    function assign(value) {
        if (confirm || !session.saved || (value !== undefined && (blocked || !acceptsInput(slot, value))))
            return;
        if (value === "shortcuts") {
            openShortcuts();
            return;
        }
        if (value === "profileCycle") {
            cycleIssue = "";
            cycle = host.cyclePlan(session.current, uid + "/" + field);
            actions.reset();
            return;
        }
        if (value === "layer" && mainLayer.some(k => k !== slot)) {
            moving = true;
            return;
        }
        macroIssue = "";
        session.change(field, value);
        actions.mods = 0;
    }
    function moveLayer() {
        const next = Object.assign({}, session.overrides);
        const previous = mainLayer.filter(k => k !== slot);
        for (const target of previous.concat(slot)) {
            const name = key(target, false);
            const value = target === slot ? "layer" : "off";
            const id = uid + "/" + name;
            if (session.inherited(name) === value)
                delete next[id];
            else
                next[id] = value;
        }
        session.replace(next);
        moving = false;
    }
    function selectMouse(name) {
        if (!mouse || !units.includes(name))
            return;
        slot = name;
        open();
    }
    onAboutToHide: ++opening
    onAboutToShow: {
        if (!mouse) slot = "F1";
        shifted = false;
        accessIssue = accessReview = "";
        moving = sharing = false;
        cycle = null;
        macroIssue = "";
        refreshMacros();
        actions.reset();
    }
    Shortcut {
        sequence: "Escape"
        enabled: panel.visible && panel.permitting
        autoRepeat: false
        onActivated: panel.cancelAccess()
    }
    Connections {
        target: panel.session
        function onCurrentChanged() { panel.close(); }
        function onSelectedUidChanged() { panel.close(); }
        function onEditsChanged() { panel.accessReview = ""; }
        function onProfileChanged() {
            panel.moving = panel.sharing = false;
            panel.macroIssue = "";
            if (panel.visible) panel.refreshMacros();
        }
    }
    width: 900
    height: 550
    contentItem: Item {
        Ink {
            x: 4
            height: 38
            width: panel.mouse ? 465 : 334
            text: (panel.session.lockOwner(panel.field) ? "Locked to " : "Assignments  /  ") + panel.owner
            display: true
            font.pixelSize: 18
            Help { text: parent.truncated ? parent.text : "" }
        }
        Cap {
            x: panel.mouse ? 486 : 344
            width: 134
            height: 38
            objectName: "sharedMacros"
            visible: !panel.scroll
            text: "Shared macros…"
            hint: "Manage macros shared by the profiles of " + panel.owner + "."
            enabled: visible && !panel.confirm && !panel.blocked && panel.session.saved
            onClicked: panel.openLibrary()
        }
        Cap {
            x: panel.mouse ? 628 : 486
            width: panel.mouse ? 122 : 134
            height: 38
            objectName: "editMacro"
            visible: !panel.scroll
            text: ["macro", "macroLink"].includes(panel.action(panel.slot, panel.shifted)?.type) ? "Edit macro…" : "Macro…"
            enabled: visible && !panel.confirm && !panel.blocked && panel.session.saved
            hint: "Record or build a sequence, or load a saved macro for " + panel.slotLabel + "."
            onClicked: panel.editMacro()
        }
        Ink {
            visible: panel.scroll
            x: 486
            width: 264
            height: 38
            horizontalAlignment: Text.AlignHCenter
            stamp: true
            text: "Wheel rotation   /   Trial"
        }
        Cap {
            id: fnKey
            visible: !panel.mouse
            x: 628
            width: 122
            height: 38
            objectName: "actionFn"
            text: "Fn row…"
            enabled: !panel.confirm
            hint: panel.fnUsage
            onClicked: panel.invert(fnKey)
        }
        Cap {
            x: 758
            width: 114
            height: 38
            objectName: "actionsDone"
            text: "Done"
            ivory: true
            onClicked: panel.close()
        }
        AssignmentSlots {
            id: buttons
            y: 52
            editor: panel
            browser: actions
        }
        ActionList {
            id: actions
            assignmentSlots: buttons
            macroRows: panel.scroll ? [] : panel.shared
            visible: !panel.reviewing
            x: 406
            y: 52
            width: 466
            height: 357
            enabled: !panel.confirm && !panel.blocked && panel.session.saved
            session: panel.session
            shifted: panel.shifted
            unavailable: panel.nativeSlot ? "Choose an action on Primary to customize this button." :
                         panel.layerKey ? "Choose another control for a G-Shift action." : ""
            selected: panel.action(panel.slot, panel.shifted)
            slot: panel.slot
            field: panel.field
            owner: panel.owner
            onChosen: code => panel.drop(panel.slot, code)
        }
        Item {
            x: 406
            y: 52
            width: 466
            height: 357
            visible: panel.reviewing
            Ink {
                width: parent.width
                height: 36
                display: true
                text: "Profile Cycle   /   " + panel.slotLabel + (panel.shifted ? "   ·   G-Shift" : "")
                font.pixelSize: 18
            }
            Well {
                y: 45
                width: parent.width
                height: 249
                base: "#142429"
                Ink {
                    x: 14
                    height: 34
                    stamp: true
                    text: "Cycle order"
                }
                Ink {
                    x: 246
                    height: 34
                    stamp: true
                    text: "Current action"
                }
                Ink {
                    anchors.centerIn: parent
                    visible: !review.count
                    text: "No available profiles"
                }
                ListView {
                    id: review
                    objectName: "cycleList"
                    anchors.fill: parent
                    anchors.margins: 8
                    anchors.topMargin: 34
                    spacing: 4
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: panel.cycle?.parts ?? []
                    delegate: Item {
                        id: row
                        required property var modelData
                        required property int index
                        width: review.width - rail.gutter
                        height: 48
                        Ink {
                            x: 6
                            width: 220
                            height: 25
                            text: row.modelData.title
                            color: row.modelData.disabled ? "#aebcc1" : "#cdf4eb"
                            Help { text: parent.text }
                        }
                        Ink {
                            x: 6
                            y: 24
                            width: 220
                            height: 20
                            font.pixelSize: 13
                            color: "#aebcc1"
                            text: row.modelData.disabled ? "Disabled   ·   skipped" : row.index === 0 ? "Default" : "Variant"
                        }
                        Ink {
                            x: 238
                            width: parent.width - x - 6
                            height: 25
                            text: row.modelData.label
                            Help { text: parent.text }
                        }
                        Ink {
                            x: 238
                            y: 24
                            height: 20
                            font.pixelSize: 13
                            color: "#aebcc1"
                            text: !Object.keys(row.modelData.previous).length ? "Inherited" :
                                row.modelData.label === "Profile Cycle" ? "Unchanged" : "Custom"
                        }
                    }
                }
                ListScroll { id: rail; view: review }
            }
            Ink {
                y: 300
                width: parent.width
                height: 56
                font.pixelSize: 14
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                text: "Each press selects the next enabled profile for this game. The pin follows the selection. The default stays the same."
            }
        }
        Well {
            y: 421
            width: parent.width
            height: 51
            base: "#141e23"
            Ink {
                x: 12
                width: parent.width - 24
                height: parent.height
                objectName: "assignmentStatus"
                font.pixelSize: 14
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                color: panel.macroIssue || panel.systemIssue || panel.problem || panel.accessIssue || panel.confirm ? "#ffbe87" : "#c1dfd8"
                text: buttons.dragging ? buttons.feedback
                    : panel.macroIssue ? panel.macroIssue
                    : panel.sharing ? panel.sharingReview()
                    : panel.reviewing ? panel.cycleIssue || panel.cycle.error ||
                    "Assign " + panel.slotLabel + " across " + panel.cycle.parts.length + " profiles? This changes " +
                    panel.cycle.changed + (panel.cycle.changed === 1 ? " binding." : " bindings.") + " Undo restores them together."
                    : panel.moving ? "Move G-Shift to " + panel.slotLabel + "? This disables " + panel.mainLayer.filter(k => k !== panel.slot).map(k => panel.session.buttonName(k)).join(", ") + " on the primary layer. Undo restores both changes."
                    : panel.permitting ? "Remember " + panel.device.name + " across restarts? Custom actions take over F1–F12 in the focused app. Stop releases the row without restoring other remappers."
                    : panel.playing ? "Stop macros to release their keys on this device."
                    : panel.textAccess && !panel.outputReport.textReady ? "Approve keyboard access in Plasma to send text. Cancel request closes the prompt."
                    : panel.problem || panel.systemIssue || panel.accessStatus || (panel.nativeSlot ? "Pass through sends the original click on both layers. Choose a Primary action or Disable first."
                    : panel.layerKey ? "This control holds G-Shift. Choose a different control to edit its shifted action."
                    : panel.shifted && !panel.mainLayer.length && !panel.acceptsShift ? (panel.scroll ?
                        "To use this notch action, assign Hold for G-Shift to a mouse button or enable Shared G-Shift." :
                        "Assign Hold for G-Shift on Primary or enable Shared G-Shift to use another device’s selector.")
                    : panel.scroll ? "Choose a key combination, media control or mouse action per notch. Pass through on Primary still allows a G-Shift action."
                    : panel.mouse && panel.activeControl && !panel.outputReport.unlocked ? "Mouse buttons are paused until Plasma confirms that the screen is unlocked."
                    : panel.textAccess ? "Text macros on this device type into the focused app. Locking the screen ends access."
                    : panel.binding(panel.slot) === "script" ? "Link a script and review this control in Profile settings → Scripts → Live access."
                    : panel.binding(panel.slot) === "battery" && !panel.host.alerts.desktop ? "Battery level uses Plasma notifications. Resume desktop notifications in Settings."
                    : panel.host.demo ? "Preview only. Click an action or drag it to a control. Right-click a control for options."
                    : !panel.ready ? "Restart Crosspoint to use live assignments."
                    : panel.shiftHeld ? ((panel.outputReport.shiftHolders ?? []).includes(panel.uid) ?
                        "G-Shift held here." : "G-Shift held on another device.") + " New presses use the active profile’s G-Shift layer."
                    : panel.status || (panel.mouse ? (panel.activeControl ? "Software control follows the active profile and its button lock." :
                      "Apply DPI and software control on the DPI stages page to use these actions.")
                    : panel.fnUsage))
            }
        }
        OutputKey {
            objectName: "allowMacroText"
            destination: panel.textAccess ? "stop/" + panel.uid
                : JSON.stringify([panel.uid, panel.device.instance, panel.host.active])
            x: parent.width - width
            y: 482
            width: 164
            height: 40
            visible: !panel.scroll && !panel.confirm && panel.ready && !!panel.outputReport.supportsText &&
                     (panel.activeControl || panel.textAccess)
            enabled: !panel.textBusy && (panel.textAccess || (!!panel.outputReport[panel.uid + "/textBound"] && !panel.problem))
            latched: panel.textAccess
            text: !panel.textAccess ? "Allow text…" : panel.outputReport.textReady ? "Stop text" : "Cancel request"
            hint: panel.textBusy ? "Stop text on the other device first."
                : panel.textAccess ? "End keyboard access and stop macros that contain text."
                : !enabled ? "Activate a profile with a text macro on this device first."
                : "Ask Plasma for keyboard access. Text macros on this device can type into the focused app until stopped or locked."
            onTriggered: panel.host.perform(panel.uid, panel.textAccess ? "stopText" : "startText")
        }
        Row {
            y: 482
            spacing: 8
            OutputKey {
                id: accessKey
                destination: panel.confirm ? JSON.stringify([
                    panel.session.settingDestination(panel.sharing ? panel.shareField : panel.field),
                    panel.sharing, panel.reviewing, panel.moving
                ]) : panel.remembered ? "stop/" + panel.uid : panel.accessTarget
                // After Stop the same key offers the opposite action. Keep
                // its new hint off the release result until the next visit.
                property bool stoppedHere: false
                onHoveredChanged: stoppedHere = false
                onVisualFocusChanged: if (!visualFocus && !hovered) stoppedHere = false
                visible: !panel.mouse || panel.confirm
                width: 191
                height: 40
                objectName: "actionEnable"
                text: panel.sharing ? "Allow other devices" : panel.reviewing ? "Assign Profile Cycle" : panel.moving ? "Move G-Shift" : panel.remembered ? "Stop assignments" : "Use assignments…"
                enabled: panel.sharing ? panel.session.saved : panel.reviewing ? !panel.cycle.error && !panel.cycleIssue
                    : panel.moving || (!panel.permitting && !panel.accessBlock)
                orange: panel.confirm && !panel.permitting
                showHint: !panel.permitting && !stoppedHere
                hint: panel.sharing ? "Let a held selector on another active device change future presses on this one." :
                    panel.reviewing ? "Assign this one slot to every profile in the game, including disabled profiles." : panel.moving ? "Replace the previous G-Shift assignment in this profile."
                    : panel.host.demo ? "Sample keyboard. Preview assignments here."
                    : panel.accessBlock || (panel.remembered ? "Remove assignment access. Keep the saved actions and other permissions."
                    : "Use this keyboard’s assignments across restarts. Follow the active profile or its lock.")
                onTriggered: {
                    if (panel.sharing) {
                        panel.sharing = false;
                        panel.session.change(panel.shareField, true);
                    } else if (panel.reviewing)
                        panel.assignCycle();
                    else if (panel.moving)
                        panel.moveLayer();
                    else if (panel.remembered) {
                        stoppedHere = true;
                        panel.saveAccess(false);
                    } else if (panel.accessTarget) {
                        panel.accessIssue = panel.macroIssue = "";
                        panel.accessReview = panel.accessTarget;
                        cancelKey.forceActiveFocus(Qt.TabFocusReason);
                    }
                }
            }
            OutputKey {
                width: 102
                height: 40
                visible: !panel.permitting && (panel.confirm || (!panel.mouse && !!panel.problem && panel.granted))
                text: panel.confirm ? "Cancel" : "Retry"
                objectName: "actionRetry"
                destination: panel.confirm ? "cancel" : JSON.stringify([panel.uid, panel.device.instance, panel.host.active])
                onTriggered: {
                    if (panel.reviewing)
                        panel.cycle = null;
                    else if (panel.confirm)
                        panel.moving = panel.sharing = false;
                    else
                        panel.host.perform(panel.uid, "retryActions");
                }
            }
            OutputKey {
                visible: panel.playing
                objectName: "stopMacros"
                destination: panel.uid
                width: 156
                height: 40
                orange: true
                text: "Stop macros"
                hint: "Stop macros on this device and release their keys."
                onTriggered: panel.host.perform(destination, "stopMacros")
            }
            Cap {
                width: 109
                height: 40
                objectName: "actionUndo"
                visible: !panel.confirm
                enabled: panel.session.history.length > 0
                text: "Undo"
                hint: panel.session.undoHint
                onClicked: panel.session.undo()
            }
        }
        // Keep both targets clear of the requester even before the first
        // layout pass. A second click must also miss Allow text after saving.
        Cap {
            id: cancelKey
            objectName: "cancelAssignmentAccess"
            x: 388
            y: 482
            width: 102
            height: 40
            visible: panel.permitting
            text: "Cancel"
            showHint: false
            onClicked: panel.cancelAccess()
        }
        Cap {
            objectName: "confirmAssignmentAccess"
            x: 498
            y: 482
            width: 191
            height: 40
            visible: panel.permitting
            text: "Enable and remember"
            orange: true
            enabled: panel.permitting && panel.accessReview === panel.accessTarget
            showHint: false
            onClicked: panel.saveAccess(true)
        }
    }
}

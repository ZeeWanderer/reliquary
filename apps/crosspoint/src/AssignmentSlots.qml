pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: bank
    required property var editor
    required property ActionList browser
    readonly property Item menuScope: menu.visible ? menu.contentItem : null
    readonly property string changeBlock: !editor.session.saved ? "Resolve the profile error first."
        : editor.blocked ? browser.unavailable : ""
    width: 388
    height: 365
    enabled: !bank.editor.confirm
    Row {
        spacing: 8
        Repeater {
            model: ["Primary", "G-Shift"]
            NavigationKey {
                required property int index
                required property string modelData
                objectName: index ? "actionShifted" : "actionPrimary"
                marks: bank.editor.session.marks(bank.editor.branch + (index ? "shifted" : "primary"))
                activityHint: index && (marks & 1) ? "G-Shift held for the active profile" : ""
                text: modelData
                latched: bank.editor.shifted === !!index
                width: 110
                height: 36
                hint: index ? "Choose actions while holding G-Shift." : "Edit actions without G-Shift."
                onClicked: {
                    if (bank.editor.shifted !== !!index) {
                        bank.editor.shifted = !!index;
                        if (!bank.browser.matches.length)
                            bank.browser.reset();
                    }
                }
            }
        }
        NavigationKey {
            id: share
            objectName: "actionSharedShift"
            marks: bank.editor.session.marks(bank.editor.branch + "shared")
            activityHint: marks & 1 ? "accepting G-Shift from another device" : ""
            width: 152
            height: 36
            text: "Shared G-Shift"
            enabled: bank.editor.session.saved
            latched: bank.editor.acceptsShift
            hint: (latched ? "Stop accepting G-Shift from other devices." :
                "Let another active keyboard or mouse select this device’s G-Shift layer.") +
                "\n" + bank.editor.session.source(bank.editor.shareField)
            onClicked: bank.editor.requestSharing()
        }
    }
    Item {
        id: keys
        y: 46
        width: parent.width
        height: 184
        readonly property int columns: bank.editor.mouse ? 3 : 4
        readonly property bool compact: bank.editor.mouse && bank.editor.units.length > 9
        readonly property int rowHeight: compact ? 43 : 57
        Repeater {
            id: controls
            model: bank.editor.units
            NavigationKey {
                id: slotKey
                required property int index
                required property string modelData
                readonly property string name: bank.editor.key(modelData, bank.editor.shifted)
                readonly property string description: bank.editor.label(modelData)
                readonly property bool original: description === modelData && !bank.editor.macro(modelData)
                // The last pair shares a full row below the three button banks.
                readonly property int row: Math.floor(index / keys.columns)
                readonly property int count: Math.min(keys.columns, controls.count - row * keys.columns)
                x: (index % keys.columns) * (width + 4)
                y: row * (keys.rowHeight + 4)
                width: Math.floor((keys.width + 4) / Math.max(1, count)) - 4
                height: keys.rowHeight
                latched: bank.editor.slot === modelData
                objectName: "actionSlot_" + modelData
                marks: bank.editor.session.marks(bank.editor.branch + (bank.editor.shifted ? "shifted/" : "primary/") + modelData)
                readonly property string lockTitle: bank.editor.session.lockOwner(name)
                customHint: lockTitle && lockTitle !== bank.editor.session.profile.title && (marks & 2)
                    ? "local action hidden by " + lockTitle : ""
                text: bank.editor.session.buttonName(modelData) + "   " + bank.editor.label(modelData)
                readonly property bool restricted: bank.editor.shifted && (bank.editor.mainLayer.includes(modelData) ||
                    bank.editor.nativeButton(modelData))
                readonly property bool targeted: bank.destination === slotKey
                readonly property bool usable: targeted && !restricted && modelData !== bank.origin &&
                    bank.editor.acceptsInput(modelData, bank.payload)
                readonly property var value: bank.editor.binding(modelData)
                readonly property bool movable: !restricted && !!value && !["native", "off"].includes(value)
                hint: bank.editor.session.buttonName(modelData, true) + " · " + bank.editor.label(modelData) +
                    " · " + (lockTitle ? "Editing " + lockTitle + " across profiles" : bank.editor.session.source(name)) +
                    (bank.editor.session.scrollInput(modelData) ? "\nTrial · One action per notch." : "") +
                    (movable ? "\nDrag to another control. " : "\n") + "Right-click for options."
                showHint: !bank.dragging && !menu.visible
                onClicked: bank.editor.slot = modelData
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                        bank.showOptions(slotKey, width / 2, height / 2);
                        event.accepted = true;
                    }
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: point => bank.showOptions(slotKey, point.position.x, point.position.y)
                }
                AssignmentDrag {
                    board: slotKey.movable ? bank : null
                    action: slotKey.value
                    fromSlot: slotKey.modelData
                    caption: slotKey.description
                }
                Rectangle {
                    anchors.fill: parent
                    visible: slotKey.targeted
                    radius: 6
                    color: "transparent"
                    border.width: 2
                    border.color: slotKey.usable ? "#95f6d7" : "#ff986b"
                }
                contentItem: Column {
                    spacing: 0
                    Ink {
                        text: bank.editor.session.buttonName(slotKey.modelData)
                        color: slotKey.ink
                        width: parent.width
                        height: slotKey.original ? parent.height : keys.compact ? 18 : 25
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: keys.compact ? 14 : 16
                    }
                    Ink {
                        visible: !slotKey.original
                        text: slotKey.description
                        color: slotKey.ivory ? "#3b444a" : "#b6ddd6"
                        width: parent.width
                        height: keys.compact ? 16 : 19
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 12
                    }
                }
                Rectangle {
                    objectName: "macroBadge"
                    x: 7
                    y: 6 + slotKey.travel
                    width: 14
                    height: 14
                    radius: 3
                    visible: bank.editor.macro(slotKey.modelData)
                    color: bank.editor.session.definition(bank.editor.binding(slotKey.modelData))?.color ?? "#91b6b4"
                    border.color: "#65212b2e"
                    Ink {
                        anchors.centerIn: parent
                        font.pixelSize: 10
                        text: "M"
                        color: parent.color.hslLightness > .53 ? "#11191c" : "#ffffff"
                    }
                }
            }
        }
    }
    Well {
        y: 235
        width: parent.width
        height: 72
        base: "#142429"
        Ink {
            x: 12
            y: 5
            width: parent.width - 24
            height: 31
            display: true
            text: bank.editor.slotLabel + "   /   " + (bank.editor.macro(bank.editor.slot) ?
                (bank.editor.binding(bank.editor.slot)?.type === "macroLink" ? "Linked   ·   " : "Macro   ·   ") + bank.editor.label(bank.editor.slot) : bank.editor.label(bank.editor.slot) === bank.editor.slot ?
                "Standard function key" : bank.editor.label(bank.editor.slot))
        }
        Ink {
            x: 12
            y: 35
            width: parent.width - 24
            height: 27
            font.pixelSize: 13
            text: bank.editor.blocked ? (bank.editor.layerKey ? "G-Shift selector" : "Primary passes through to the mouse") +
                (bank.editor.action(bank.editor.slot, true) !== "base" ? "   ·   Saved action inactive" : "") :
                bank.editor.session.source(bank.editor.field) + "   ·   " + (bank.editor.action(bank.editor.slot, bank.editor.shifted) === "base" ?
                "Follows primary" : bank.editor.session.defaults ? "Shared by new profiles" :
                "Defaults   /   " + bank.editor.session.actionLabel(bank.editor.session.inherited(bank.editor.field)))
            color: "#c2cdcf"
        }
    }
    Row {
        y: 317
        spacing: 6
        Cap {
            width: 112
            height: 40
            text: bank.editor.session.defaults ? "Reset" : bank.editor.own ? "Inherit" : "Keep"
            id: sourceKey
            objectName: "actionSource"
            enabled: bank.editor.session.saved && (bank.editor.own || (!bank.editor.session.defaults && !bank.editor.blocked))
            hint: !enabled && bank.changeBlock ? bank.changeBlock :
                bank.editor.own || bank.editor.session.defaults ? bank.editor.session.sourceHint(bank.editor.field) :
                "Keep this action in " + bank.editor.owner + " even if Defaults changes later."
            onClicked: bank.editor.own ? bank.editor.assign(undefined) : bank.editor.session.keep(bank.editor.field)
        }
        Cap {
            width: 98
            height: 40
            id: disableKey
            objectName: "actionDisable"
            text: "Disable"
            enabled: !bank.editor.blocked && bank.editor.action(bank.editor.slot, bank.editor.shifted) !== "off" && bank.editor.session.saved
            hint: bank.changeBlock || (!enabled ? "This control is already disabled." :
                  bank.editor.scroll ? "Ignore each notch in this direction on this layer."
                                     : "Ignore this control while software assignments are active.")
            onClicked: bank.editor.assign("off")
        }
        Cap {
            width: 166
            height: 40
            id: originalKey
            objectName: "actionReset"
            // Disable already supplies the factory action for an inactive button.
            readonly property var factory: bank.editor.session.profile.values[bank.editor.field]
            readonly property var targetAction: bank.editor.mouse && !bank.editor.shifted && factory === "off"
                                                 ? "native" : factory
            text: bank.editor.shifted ? "Use primary" : bank.editor.mouse ? bank.editor.host.actionLabel(targetAction) : "Send " + bank.editor.slot
            hint: bank.changeBlock || (!enabled ? "This control already uses that action." :
                targetAction === "native" && !bank.editor.scroll
                ? "Send the raw button. This does not run an onboard assignment."
                : "Set this slot to " + bank.editor.host.actionLabel(targetAction) + " even if Defaults differs.")
            enabled: !bank.editor.blocked && bank.editor.action(bank.editor.slot, bank.editor.shifted) !== targetAction && bank.editor.session.saved
            onClicked: bank.editor.assign(targetAction)
        }
    }

    property int epoch: 0
    property var source: null
    property string origin: ""
    property var payload
    property string caption: ""
    property point pointer
    property Item destination: null
    readonly property bool dragging: !!source
    readonly property string feedback: {
        if (!destination)
            return "Drag to a control. Release outside the keys or press Escape to cancel.";
        if (destination.modelData === origin)
            return "Release here to keep the original assignment.";
        if (destination.restricted)
            return bank.editor.mainLayer.includes(destination.modelData)
                ? "This control holds G-Shift. Choose another control."
                : "Pass through is active. Choose a Primary action or Disable first.";
        const name = bank.editor.session.buttonName(destination.modelData);
        if (!destination.usable)
            return name + " accepts key combinations, media controls and mouse actions only.";
        if ((typeof payload === "string" && payload.startsWith("macro:")) || payload?.type === "macroLink")
            return "Link “" + caption + "” to " + name + " · " + bank.editor.owner;
        if (payload === "layer" && bank.editor.mainLayer.length)
            return "Release to review moving G-Shift to " + name + ".";
        if (payload === "profileCycle")
            return "Release to review Profile Cycle on " + name + " across this game.";
        if (payload === "shortcuts")
            return "Release to choose an action for " + name + ".";
        return (origin ? "Copy " : "Assign ") + caption + " to " + name + " · " + bank.editor.owner;
    }
    function invalidate() {
        ++epoch;
        cancelTransfer();
        menu.close();
    }
    function beginTransfer(handler, from, value, text, position) {
        if (!enabled || !visible || !editor.visible || !editor.session.saved || menu.visible || dragging)
            return;
        // Defaults can point into another macro library. Carry its resolved
        // definition across that boundary, just like Keep in the inspector.
        if (value?.type === "macroLink") {
            const local = editor.session.local;
            const field = editor.key(from, editor.shifted);
            const effective = editor.session.edits[field] === "base" ? editor.key(from, false) : field;
            if (!(effective in local))
                value = editor.session.definition(value);
        }
        if (!value)
            return;
        source = handler;
        origin = from;
        payload = value;
        caption = text;
        aim(handler, position);
    }
    function aim(handler, position) {
        if (handler !== source)
            return;
        pointer = mapFromItem(null, position.x, position.y);
        for (let i = 0; i < controls.count; ++i) {
            const key = controls.itemAt(i);
            if (key?.visible && key.enabled && key.contains(key.mapFromItem(bank, pointer.x, pointer.y))) {
                destination = key;
                return;
            }
        }
        destination = null;
    }
    function cancelTransfer(handler = null) {
        if (handler && handler !== source)
            return;
        source = destination = null;
        payload = undefined;
        origin = caption = "";
    }
    function finishTransfer(handler, position) {
        if (source !== handler)
            return;
        aim(handler, position);
        const target = destination?.usable ? destination.modelData : "";
        const value = payload;
        cancelTransfer();
        if (target && bank.Window.window?.active)
            editor.drop(target, value);
    }

    Connections {
        target: bank.editor
        function onSharedChanged() { bank.invalidate(); }
        function onShiftedChanged() { bank.invalidate(); }
        function onAboutToHide() { bank.invalidate(); }
        function onConfirmChanged() { bank.invalidate(); }
    }
    Connections {
        target: bank.editor.session
        function onProfileChanged() { bank.invalidate(); }
        function onOverridesChanged() { bank.invalidate(); }
    }
    Connections {
        target: bank.Window.window
        function onActiveChanged() { if (!bank.Window.window?.active) bank.invalidate(); }
        function onWidthChanged() { bank.invalidate(); }
        function onHeightChanged() { bank.invalidate(); }
    }
    Shortcut {
        enabled: bank.dragging
        sequence: "Escape"
        onActivated: bank.invalidate()
    }
    Rectangle {
        parent: bank.editor.contentItem
        visible: bank.dragging
        objectName: "assignmentDrag"
        z: 5
        width: Math.min(245, legend.implicitWidth + 22)
        height: 33
        x: Math.max(0, Math.min(parent.width - width, bank.pointer.x + bank.x + 13))
        y: Math.max(0, Math.min(parent.height - height, bank.pointer.y + bank.y - height - 12))
        color: "#12292b"
        border.color: bank.destination && !bank.destination.usable ? "#ff986b" : "#83cfb8"
        radius: 6
        Ink {
            id: legend
            x: 11
            width: parent.width - 22
            height: parent.height
            font.pixelSize: 14
            color: "#b3f7de"
            text: bank.caption
        }
    }

    function showOptions(key, px, py) {
        if (dragging || !enabled || !editor.session.saved)
            return;
        editor.slot = key.modelData;
        key.forceActiveFocus(Qt.MouseFocusReason);
        const point = key.mapToItem(bank, px, py);
        menu.x = Math.max(0, Math.min(width - menu.width, point.x));
        menu.y = Math.max(0, Math.min(height - menu.height, point.y));
        menu.open();
    }
    CommandMenu {
        id: menu
        prefix: "slotMenu_"
        readonly property var value: bank.editor.action(bank.editor.slot, bank.editor.shifted)
        readonly property string kind: typeof value === "string" ? value.split(":")[0] : "macro"
        entries: [
            ["search", bank.editor.blocked ? "Edit Primary" : "Find action…"],
            ...(bank.editor.scroll ? [] : [["edit",
                kind === "launch" ? "Launch shortcuts…" : kind === "macro" ? "Edit macro…" : "Create macro…"]]),
            ["source", bank.editor.session.defaults ? "Reset to built-in" : bank.editor.own ? "Inherit from Defaults" : "Keep current action"],
            ["original", originalKey.text],
            ["disable", "Disable"]
        ]
        blockedReason: command => {
            switch (command) {
            case "edit": return bank.changeBlock;
            case "source": return sourceKey.enabled ? "" : sourceKey.hint;
            case "original": return originalKey.enabled ? "" : originalKey.hint;
            case "disable": return disableKey.enabled ? "" : disableKey.hint;
            default: return "";
            }
        }
        onChosen: command => {
            const panel = bank.editor;
            switch (command) {
            case "source": sourceKey.click(); break;
            case "original": originalKey.click(); break;
            case "disable": disableKey.click(); break;
            case "search":
                if (panel.blocked)
                    panel.shifted = false;
                bank.browser.focusSearch();
                break;
            case "edit":
                if (panel.scroll) break;
                if (kind === "launch") panel.openShortcuts();
                else panel.editMacro();
                break;
            }
        }
    }
}

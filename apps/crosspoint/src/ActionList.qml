pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property Session session
    readonly property var host: session.host
    property int remainingSteps: -1
    readonly property bool recording: remainingSteps >= 0
    property var assignmentSlots: null
    property var macroRows: []
    function focusSearch() {
        query.forceActiveFocus(Qt.ShortcutFocusReason);
        query.selectAll();
    }
    property bool shifted: false
    property var selected: null
    property string slot: ""
    property string unavailable: ""
    property string owner: ""
    property string field: ""
    readonly property string tag: recording ? "macro" : "action"
    readonly property bool mouse: session.selectedDevice.page === 1
    readonly property bool scroll: !recording && mouse && session.scrollInput(slot)
    // Changing between wheel directions and buttons changes the categories.
    // Do not carry over a group index that now identifies another category.
    onScrollChanged: if (query) reset()
    signal chosen(string code)
    function reset() {
        group = mods = 0;
        query.clear();
    }
    readonly property var catalog: host.actionList()
    readonly property var groups: ["All", "Keys", "Shortcuts", "Media", "Mouse", "Plasma"]
        .concat(mouse && !recording && !scroll ? ["DPI"] : [])
        .concat(scroll ? [] : recording ? ["System"] : ["Layers", "Profiles", "System", "Macros"])
        .concat(commands.length ? ["Game"] : [])
    // Copy a game's current shortcut. It stays independent of later lighting edits.
    readonly property var commands: {
        const result = [], seen = new Set(), titles = new Set();
        const sources = session.commandSources();
        for (const source of sources) {
            for (const field of session.commandFields(source.values)) {
                const keys = source.values[field];
                if (typeof keys !== "string" || !keys) continue;
                const action = host.commandAction(keys);
                const identity = field + "\u0000" + action;
                if (!action || seen.has(identity)) continue;
                seen.add(identity);
                const title = session.commandName(field);
                const suffix = titles.has(title) ? "_" + field + "_" + action : "";
                titles.add(title);
                result.push({group:"Game", title, suffix, action, label:host.actionLabel(action), keyboard:source.name});
            }
        }
        if (sources.length > 1)
            result.sort((a,b) => a.title.localeCompare(b.title));
        return result;
    }
    property int group: 0
    property int mods: 0
    readonly property var modNames: ["Ctrl", "Alt", "Shift", "Super"]
    readonly property string prefix: modNames.filter((m, i) => mods & (1 << i)).map(m => m + "+").join("")
    // Keep device capabilities and labels independent of the search term.
    readonly property var candidates: {
        const extra = mouse && !recording && !scroll ? Array.from(catalog.dpi) : [];
        if (!recording && !scroll) {
            extra.push(shifted ? {group:"Layers", action:"base", title:"Use primary action"} :
                {group:"Layers", action:"layer", title:"Hold for G-Shift"});
            extra.push({group:"Profiles", title:"Profile Cycle", action:"profileCycle"});
            extra.push({group:"Profiles", title:"Profile script", action:"script"});
            if (session.selectedDevice.batteryAction || session.selectedDevice.battery)
                extra.push({group:"System", title:"Battery level", action:"battery"});
        }
        const launch = {group:"System", title:"Launch shortcuts…", action:"shortcuts"};
        if (!recording && !scroll)
            extra.push(launch);
        // The common shortcuts stay first in the macro editor.
        const rows = extra.concat(Array.from(catalog.shortcuts), recording ? [launch] : [],
                                  macroRows, Array.from(catalog.plasma), commands);
        for (const item of catalog.ordinary) {
            if (item.group === "System" && (scroll || recording)) continue;
            rows.push(item);
        }
        return rows;
    }
    function label(entry) {
        return entry.group === "Keys" ? prefix + entry.title : entry.label ?? entry.title;
    }
    readonly property var aliases: ({
        "mouse:back": ["mouse button 4", "button 4"],
        "mouse:forward": ["mouse button 5", "button 5"],
        "media:mute": ["mute speakers", "volume mute"],
        up: ["dpi up"], down: ["dpi down"], shift: ["hold shift dpi"],
        layer: ["g-shift"], shortcuts: ["launch shortcuts"]
    })
    readonly property var matches: {
        const term = query.text.trim().toLowerCase().replace(/^double click$/, "double-click");
        const exact = [], partial = [];
        for (const entry of candidates) {
            if ((group && entry.group !== groups[group]) || (mods && entry.group !== "Keys"))
                continue;
            if (!term || term === entry.group.toLowerCase()) {
                partial.push(entry);
                continue;
            }
            const title = entry.title.toLowerCase();
            const name = label(entry).toLowerCase();
            const other = aliases[entry.action] ?? [];
            const wheel = entry.action.startsWith("wheel:") ? entry.action.replace(":", " ") : "";
            if (term === title || term === name || term === wheel || other.includes(term))
                exact.push(entry);
            else if (title.includes(term) || name.includes(term) || wheel.includes(term) || other.some(a => a.includes(term)))
                partial.push(entry);
        }
        return exact.length ? exact : partial;
    }
    function code(entry) {
        return entry.group === "Keys" ? prefix + entry.action : entry.action;
    }
    function restriction(entry) {
        if (recording && !remainingSteps) return "Macro full";
        if (entry.action === "shortcuts" || entry.link) return "";
        if (recording) {
            const step = host.macroInput(code(entry));
            if (step.cost)
                return step.cost <= remainingSteps ? "" : "Needs " + step.cost + " steps";
        } else if (host.validAction(field, code(entry))) {
            return "";
        }
        return mods ? "Repeated key" : "Unavailable";
    }
    function eligible(entry) {
        return !restriction(entry);
    }
    onSlotChanged: if (query) query.cursorRow = -1
    onShiftedChanged: if (query) query.cursorRow = -1
    MatchField {
        id: query
        objectName: panel.tag + "Query"
        width: parent.width - 152
        height: 36
        color: "#c3f8e9"
        maximumLength: 44
        placeholderText: panel.recording ? "Find a macro action" : "Find an action for " + panel.session.buttonName(panel.slot)
        scroll: gutter
        eligible: entry => !panel.unavailable && panel.eligible(entry)
        onPicked: entry => panel.chosen(panel.code(entry))
    }
    Choice {
        anchors.right: parent.right
        objectName: panel.tag + "Group"
        width: 144
        height: 36
        labels: panel.groups
        current: panel.group
        hint: "Filter actions by category."
        onChosen: i => { panel.mods = 0; panel.group = i; }
    }
    Row {
        y: 45
        spacing: 6
        Repeater {
            model: panel.modNames
            Cap {
                required property int index
                required property string modelData
                width: (panel.width - 18) / 4
                height: 35
                latched: !!(panel.mods & (1 << index))
                text: modelData
                objectName: panel.tag + "Mod_" + modelData
                hint: "Include " + modelData + " in the next key combination."
                onClicked: {
                    panel.group = 0;
                    panel.mods ^= 1 << index;
                }
            }
        }
    }
    Well {
        y: 90
        width: parent.width
        height: parent.height - y
        Ink {
            anchors.centerIn: parent
            width: parent.width - 42
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            visible: !!panel.unavailable || !list.count
            text: panel.unavailable || (panel.groups[panel.group] === "Macros" && !panel.macroRows.length
                ? "No shared macros here. Choose Macro… to create one for " + panel.owner + "." : "No matching actions")
        }
        ListView {
            id: list
            objectName: panel.tag + "Results"
            anchors.fill: parent
            anchors.margins: 7
            model: panel.unavailable ? [] : panel.matches
            clip: true
            spacing: 4
            boundsBehavior: Flickable.StopAtBounds
            delegate: Cap {
                id: entry
                required property int index
                required property var modelData
                readonly property string code: panel.code(modelData)
                readonly property bool picker: code === "shortcuts"
                readonly property string label: panel.label(modelData)
                readonly property string reason: panel.restriction(modelData)
                objectName: modelData.group === "Game" ? (panel.recording ? "macroGame_" : "bindGame_") + modelData.title + modelData.suffix : panel.tag + "_" + code
                width: list.width - gutter.gutter
                height: 38
                enabled: !reason
                MatchCursor { visible: entry.index === query.cursorRow }
                latched: modelData.link ? panel.session.equal(panel.selected, modelData.link) : picker ? typeof panel.selected === "string" && panel.selected.startsWith("launch:") : code === panel.selected
                text: (["Shortcuts", "Game", "Plasma"].includes(modelData.group) ? modelData.title + "   ·   " : "") + label
                hint: reason ? (reason === "Repeated key" ? "Release the matching modifier to assign this key."
                    : panel.recording ? reason + ". Remove steps or reduce the notch count to make room." : reason)
                    : modelData.link ? "Link “" + text + "” from " + panel.owner + ". Editing it later changes all linked controls."
                    : code === "shortcuts" ? (panel.recording ? "Insert a named application, file, folder or web shortcut."
                    : "Create or assign an application, document, folder or web shortcut.")
                    : code === "battery" ? (panel.host.alerts.desktop ? "Show this device’s latest tray charge in a Plasma notification."
                        : "Desktop notifications are paused. Resume them in Settings to see the charge.")
                    : code === "shift" ? "Use the Shift DPI stage only while holding this button."
                    : code === "goToShift" ? "Select the Shift DPI stage. It stays selected when you release the button."
                    : code === "mouse:back" || code === "mouse:forward" ?
                        label + (code === "mouse:back" ? " · Mouse button 4." : " · Mouse button 5.")
                    : code === "mouse:double" ? (panel.recording ? "Insert two left clicks. This counts as two steps." : "Send two left clicks on each press.")
                    : code === "layer" ? "Hold this control to use the G-Shift assignments on this device."
                    : code === "base" ? "Follow this control’s primary action, including future changes."
                    : code === "script" ? "Send presses and releases to a reviewed script. Link it and allow outputs in Profile settings → Scripts."
                    : code === "profileCycle" ? "Review this control across a game’s profiles. Each press selects the next enabled profile."
                    : code.startsWith("wheel:") ? text + (panel.recording ? " one tick. Select the step to change the tick count."
                        : panel.scroll ? " one tick per notch." : " once, then every 100 ms while held.")
                    : code.startsWith("audio:") ? "Each press selects the next available default " + (code === "audio:input" ? "input" : "output") + " for the entire desktop."
                    : modelData.group === "Plasma" ? text + " is a Plasma default. If you changed it, choose your own key combination instead."
                    : modelData.group === "Game" ? "Copy " + text + (modelData.keyboard ? " from " + modelData.keyboard : "")
                        + (panel.recording ? " into this macro." : " to " + panel.session.buttonName(panel.slot) + ".")
                        + " Later command edits stay separate."
                    : panel.recording ? "Insert " + text + " into this macro." : "Assign " + text + " to " + panel.session.buttonName(panel.slot) + " in " + panel.owner + "."
                showHint: !panel.assignmentSlots?.dragging
                onClicked: panel.chosen(code)
                AssignmentDrag {
                    board: panel.assignmentSlots
                    action: entry.code
                    caption: entry.text
                }
                contentItem: Item {
                    Ink {
                        x: 12
                        width: parent.width - 138
                        height: parent.height
                        text: entry.text
                        color: entry.ink
                    }
                    Ink {
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        height: parent.height
                        stamp: !entry.reason
                        text: entry.reason || entry.modelData.group
                        font.pixelSize: entry.reason ? 13 : 11
                        color: entry.reason ? "#ffbd90" : entry.ivory ? "#384146" : "#b8c8ce"
                    }
                }
            }
        }
        ListScroll { id: gutter; view: list }
    }
}

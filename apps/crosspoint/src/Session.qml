pragma ComponentBehavior: Bound
import QtQuick
import "Keys.js" as Legends
import "Navigation.js" as Navigation

QtObject {
    id: session
    required property var host
    property int current: host.initial
    property var profile: host.load(current)
    property var stored: profile.edits
    property var overrides: profile.effective
    readonly property var panels: selectedDevice.profilePanels ?? []
    readonly property var locks: profile.locks
    readonly property var locked: panels.filter(p => locks[selectedDevice.uid + "/" + p.id])
    readonly property string lockSummary: locked.map(p => p.label + " · " + locks[selectedDevice.uid + "/" + p.id]).join("\n")
    function lockOwner(name, uid = selectedDevice.uid) {
        return defaults ? "" : locks[uid + "/" + host.panelFor(name)] ?? "";
    }
    readonly property var panelCatalog: host.panelCatalog()
    function unitName(uid, detail = false) {
        const device = roster.find(d => d.uid === uid);
        const label = device?.name || host.savedDeviceName(uid) || uid.slice(0, 5);
        if (!device?.online)
            return "Offline · " + label;
        return detail && device.link ? label + " · " + device.link : label;
    }
    function setLock(uid, panel, lock) {
        if (host.lockPanel(current, uid, panel, lock))
            refreshFields();
    }
    readonly property var roster: host.devices
    readonly property var lightingMembers: Object.keys(stored).filter(k => k.endsWith("/syncLighting") && stored[k]).map(k => k.split("/")[0])
    readonly property var lightingPeers: roster.filter(d => d.lightingSyncReady)
    function settingDestination(field) {
        return JSON.stringify([selectedUid, current, profile.title, lockOwner(field), field]);
    }
    readonly property var shareable: host.syncedFields(pattern)
    readonly property var waveLabels: ({right: "Right", down: "Down", out: "Center out", in: "Center in", left: "Left", up: "Up"})
    readonly property string patternLabel: ({fixed: "Fixed", off: "Off", breathe: "Breathing", wave: "Color wave", cycle: "Color cycle", dual: "Two colors", scanner: "Scanner"})[pattern] ?? format("pattern", pattern)
    function shares(name, uid = selectedDevice.uid) {
        const prefix = uid + "/";
        return !!overrides[prefix + "syncLighting"] && host.syncedFields(overrides[prefix + "pattern"] ?? "").includes(name);
    }
    readonly property string guideProduct: selectedDevice.online && selectedDevice.product ? selectedDevice.product : "Crosspoint"
    readonly property string guidePosition: String(host.guides[guideProduct] ?? "")
    function absent(d) {
        return d.presence === "saved" || d.presence === "detached";
    }
    function connectionLabel(d) {
        if (d.provisional) return d.link + (d.presence === "identifying" ? " · Checking identity" : " · Unidentified");
        if (d.presence === "receiverOnly") return "Receiver only";
        if (d.presence === "receiver") return "USB receiver · Headset state unknown";
        if (!d.online) return (d.link ? d.link + " · " : "") + (absent(d) ? "Disconnected" : "Offline");
        const transport = d.presence === "online" && d.connectedLink ? d.connectedLink : d.link;
        return (transport || "Connected") + (d.battery ? " · " + d.battery : "");
    }
    readonly property int absentCount: roster.filter(d => absent(d)).length
    readonly property int deviceCount: roster.length - absentCount
    property string unit: host.lastUnit()
    property string pendingInstance: ""
    onRosterChanged: {
        if (!pendingInstance) return;
        const match = roster.find(d => d.instance === pendingInstance);
        if (match && match.provisional) return;
        pendingInstance = "";
        if (match && match.verified) {
            unit = match.uid;
            host.selectUnit(unit);
        }
    }
    // Copies stay in the editor across drafts. They never reach the
    // desktop clipboard, saved profile or background input service.
    property var macroClipboard: []
    // Resolve the row and its index from the same inventory. A provisional
    // row ahead of this one can disappear without changing the selection.
    readonly property var selectionRow: {
        const index = Math.max(0, roster.findIndex(d => d.uid === unit));
        return { index: index, device: roster[index] };
    }
    property var fixedDevice: null
    readonly property var selectedDevice: fixedDevice || selectionRow.device || {
        uid: "",
        name: "No devices",
        kind: "Devices",
        online: false,
        page: -1
    }
    // The offline panel replaces the instrument while it sleeps. Keep only
    // navigation here. Trials, drafts and hardware readings stay with their owners.
    readonly property string selectedUid: selectedDevice.uid
    readonly property var mixerLevels: selectedUid && host.levels.unit === selectedUid ? host.levels : ({})
    readonly property string inputIssue: mixerLevels.sourceError || mixerLevels.error || ""
    readonly property var customBranches: Navigation.custom(stored, host, eventNames, host.voiceStages)
    readonly property var activeBranches: Navigation.activity(host.output, roster, host.connected, host.active)
    readonly property bool hasActivity: host.output.outputProfile === host.active && !!activeBranches.profileOutput
    function marks(branch, uid = selectedUid) {
        const key = uid + "/" + branch;
        return (activeBranches[key] ? 1 : 0) | (customBranches[key] ? 2 : 0);
    }
    function panelMarks(panel, uid = selectedUid) {
        return marks("panels/" + (panel || "other"), uid);
    }
    function settingMarks(field, uid = selectedUid) {
        return (activeBranches[uid + "/fields/" + field] ? 1 : 0)
             | ((uid + "/" + field) in stored ? 2 : 0);
    }
    function gameMarks(appId) {
        const delivered = marks("groups/gameLighting/" + appId) & 1;
        return delivered | (appId === variant.ids?.[0] ? marks("groups/gameLighting") & 2 : 0);
    }
    // Locks includes every panel for the selected unit and retained locks
    // on other units. A lock itself is neither an edit nor an activity flag.
    readonly property int lockMarks: {
        let bits = 0;
        for (const panel of panels) bits |= panelMarks(panel.id);
        for (const key in locks) bits |= panelMarks(key.slice(key.indexOf("/") + 1), key.split("/")[0]);
        return bits;
    }
    readonly property int inspectorMarks: (marks("panels") | lockMarks | (customized ? 2 : 0))
    function buttonMarks(field) {
        return marks("buttons/primary/" + field) | marks("buttons/shifted/" + field);
    }
    readonly property int layoutCode: selectedDevice.keyboardLayout ?? 0
    readonly property var lamps: host.keyboardLayout(layoutCode)
    readonly property var layout: lamps.filter(key => !key.round)
    property string deviceSection: ""
    property int mouseBank: 0
    onSelectedUidChanged: {
        deviceSection = "";
        mouseBank = 0;
    }
    function selectDevice(index) {
        if (!roster[index])
            return;
        hover = "";
        pick(-1);
        unit = roster[index].uid;
        pendingInstance = roster[index].provisional ? roster[index].instance : "";
        if (!pendingInstance) host.selectUnit(unit);
    }
    function step(delta) {
        for (let offset = 1; offset <= roster.length; ++offset) {
            const index = (selectionRow.index + delta * offset + roster.length) % roster.length;
            if (!absent(roster[index])) {
                selectDevice(index);
                return;
            }
        }
    }
    readonly property string permissionBlock: !host.connected ? "Reconnect to the tray first."
        : !host.settingsReady ? "Resolve the settings problem first."
        : host.saving ? "Waiting for saved changes." : ""
    function rememberedAccess(device) {
        const modes = [];
        const access = device.savedAccess;
        if (device.savedDpi) modes.push("DPI");
        if (access?.lighting) modes.push(access.typing ? "lighting and typing" : "lighting");
        if (access?.visualizer) modes.push("desktop audio");
        if (access?.gameMode) modes.push("Game Mode");
        if (access?.assignments) modes.push("assignments");
        return modes.join(", ");
    }
    readonly property var savedPower: host.power[selectedDevice.uid]
    readonly property bool powerInvalid: !host.powerReadable || !!savedPower?.invalid
    readonly property var power: !powerInvalid && savedPower ? savedPower : host.powerDefaults
    readonly property string saving: host.output[selectedDevice.uid + "/powerStage"] ?? ""
    function setPower(name, value) {
        return host.setPower(selectedDevice.uid, Object.assign({}, power, { [name]: value }));
    }
    readonly property var outputRequest: host.outputAccess[selectedUid] ?? ({})
    readonly property bool live: !!host.output[selectedDevice.uid + "/enabled"]
    readonly property bool defaults: current < host.desktop
    readonly property bool game: current > host.desktop
    // A charge or presence update replaces the roster row. Rebuilding the
    // profile maps on every reading also cancels active edits and DPI trials.
    readonly property var local: forDevice(overrides, selectedUid)
    readonly property var defaultsForUnit: forDevice(profile.base, selectedUid)
    readonly property var base: Object.assign({}, profile.values, defaultsForUnit)
    readonly property var edits: Object.assign({}, base, local, {
        restColor: resolved.restColor, echoColor: resolved.echoColor,
        typingRippleRest: resolved.typingRippleRest, typingRipplePress: resolved.typingRipplePress
    })
    readonly property var fields: Object.keys(stored).sort()
    readonly property bool customized: fields.length > 0
    readonly property string typingBackground: pattern === "starlight" ? "skyColor" : pattern === "keyboardRipple" ? "rippleColor" : resolved.restField
    readonly property string typingPress: resolved.pressField
    readonly property string typingFade: resolved.fadeField
    readonly property string backgroundField: pattern === "starlight" || pattern === "keyboardRipple" || edits.typing !== "off" ? typingBackground : "baseColor"
    readonly property string colorField: key ? "k:" + key : group < 0 ? backgroundField : "g:" + group
    readonly property var resolved: host.keyPalette(defaultsForUnit, local, profile.commands, profile.categories)
    readonly property bool activeEdit: defaults || profile.title === host.active
    readonly property string pattern: typeof edits.pattern === "string" ? edits.pattern : "animation"
    readonly property bool lit: edits.pattern !== "off" && intensity > 0
    readonly property bool editingLiveLighting: activeEdit || !!lockOwner("pattern")
    readonly property bool currentOutput: Navigation.currentOutput(host.output, host.active)
    readonly property string outputWait: currentOutput ? "" : "Waiting for " + host.active + " to take effect."
    // Lighting can remain active after the keyboard input device disappears.
    // A missing listener report during startup is not a reported failure.
    readonly property bool typingInterrupted: {
        if (!host.connected || !currentOutput || !selectedDevice.online || !live || saving ||
                outputRequest.active !== "typing" || !host.output.unlocked)
            return false;
        const prefix = selectedUid + "/";
        return !!host.output[prefix + "saved"] && !!host.output[prefix + "typing"]
            && !host.output[prefix + "busy"] && !host.output[prefix + "waitingForKeyboard"]
            && !host.output[prefix + "error"] && ["echo", "ripple"].includes(host.output[prefix + "mode"])
            && host.output[prefix + "listening"] === false;
    }
    // A feed belongs to the game. Each keyboard reports separately whether
    // its layout can use the current colors.
    function feedStatus(source) {
        return host.connected && currentOutput && host.output.gameSource === source
            ? host.output.gameStatus || "" : "";
    }
    readonly property bool gameColors: host.connected && currentOutput && live
        && !!host.output[selectedDevice.uid + "/gameLighting"]
    readonly property string lightingBlock: host.demo ? "Sample devices only show a preview."
        : !host.connected ? "Reconnect to the tray first."
        : !saved || host.saveFailed ? "Save the profile first."
        : !selectedDevice.online ? "Reconnect this keyboard first."
        : !selectedDevice.identified || selectedDevice.unconfirmed || selectedDevice.provisional ? "Wake the keyboard and confirm its identity."
        : !editingLiveLighting ? "Editing " + profile.title + ". Activate it or edit " + host.active + "."
        : !currentOutput ? outputWait
        : !lit ? "Turn on lighting and raise brightness." : ""
    readonly property bool canLight: !lightingBlock
    readonly property var variants: host.variants
    readonly property var variant: variants[current] ?? ({})
    function copyTitle(source) {
        const taken = new Set(host.titles.map(t => t.toLowerCase()));
        for (let n = 1; ; ++n) {
            const suffix = n === 1 ? " copy" : " copy " + n;
            // The profile planner limits names to 80 UTF-16 code units.
            const stem = source.slice(0, 80 - suffix.length).replace(/[\uD800-\uDBFF]$/, "").trim();
            const title = stem + suffix;
            if (!taken.has(title.toLowerCase())) return title;
        }
    }
    // Keep the draft, the last write and the resident report separate.
    // A different edit can fail while the last route is still in flight.
    readonly property bool canRoute: host.settingsReady && !host.serviceStopped
    // Until the first resident report, host.active can be a saved pin or
    // Desktop. Only the demo owns its own routing decisions.
    readonly property bool routeKnown: !host.serviceStopped && (host.demo || host.connected)
    readonly property string routeLabel: host.serviceStopped ? "Offline" : routeKnown ? host.active : "Connecting…"
    readonly property string confirmedPin: routeKnown && host.activePinned ? host.active : ""
    readonly property bool pinPending: host.pinned !== confirmedPin
    readonly property bool preferencesKnown: host.settingsReady || host.saveFailed
    // The resident decides on ordinary exit. A successful local change
    // travels with the exit itself, even before the resident reads it.
    readonly property bool closeUnsaved: host.closeToTray !== host.savedCloseToTray
    readonly property bool keepOnClose: host.closeToTrayWritten ? host.savedCloseToTray
        : (host.output.closeToTray ?? host.savedCloseToTray)
    function closeAction(keep) {
        if (host.demo || host.serviceStopped || !host.connected) return "editor";
        return host.tray && keep ? "tray" : "quit";
    }
    readonly property string closeTarget: host.saveFailed ? "review"
        : host.saving ? "save" : closeAction(keepOnClose)
    readonly property string closeHint: {
        if (host.demo) return "Sample mode leaves the desktop session unchanged.";
        if (host.loading) return "Loading settings…";
        if (!preferencesKnown) return "Profile settings unavailable.";
        if (host.serviceStopped) return "The background service has stopped.";
        if (closeUnsaved)
            return host.saveFailed ? "Change not saved. Retry in the editor." : "Saving close preference…";
        if (!host.connected) return "Waiting for the Crosspoint service.";
        if (!host.tray) return "No tray detected. Closing the editor will quit Crosspoint.";
        if (keepOnClose !== host.closeToTray)
            return keepOnClose ? "The service still keeps Crosspoint in the tray on close."
                               : "The service still quits Crosspoint on close.";
        return keepOnClose ? "Keep Crosspoint running in the tray when the editor closes."
                           : "Closing the editor will quit Crosspoint.";
    }
    readonly property string switchingStatus: {
        if (host.serviceStopped) return "Service stopped";
        if (host.loading) return "Loading profiles…";
        if (!preferencesKnown) return "Profile settings unavailable";
        if (host.pinUnsaved || host.followUnsaved)
            return host.saveFailed ? "Switching changes not saved · Retry in the editor" : "Saving switching changes…";
        if (!routeKnown) return "Waiting for the service…";
        if (!pinPending && host.automatic === host.following) return "";
        return "Waiting for the service to apply changes…";
    }
    readonly property string followHint: {
        if (host.demo) return "Sample mode uses simulated focus.";
        if (switchingStatus) return switchingStatus;
        if (host.saveFailed) return "Retry the failed save in the editor to change this setting.";
        if (host.following && !host.listening)
            return confirmedPin ? "Waiting for KWin. The pinned profile stays active."
                                : "Waiting for KWin. Desktop stays active unless you pin a profile.";
        if (confirmedPin)
            return host.following ? "The pin takes priority. Unpin to follow the game in focus."
                                  : "The pin takes priority. Unpin to use Desktop.";
        return host.following ? "Follows the game in focus. Desktop is used when no game matches."
                              : "Switch profiles when a game gets focus. A pin takes priority.";
    }
    function libraryProfile(id) {
        // Read the observable list even on a miss. The library can remain
        // open while the editor adds an ID or changes the game's selection.
        return id ? (variants[host.matchOwner(id)]?.selected ?? -1) : -1;
    }
    function eventProfile(id) {
        if (variant.ids?.[0] === id)
            return current;
        return variants.find(v => v.ids?.[0] === id)?.selected ?? -1;
    }
    readonly property var integrations: host.integrations
    readonly property var eventNames: integrations.find(app => app.appId === variant.ids?.[0])?.labels ?? ({})
    function builtInGame(id) {
        return integrations.some(app => app.appId === id);
    }
    function commandName(field) {
        return profile.commandLabels?.[field] ?? (field.startsWith("cmd@") ? "Detached command" : field.slice(4));
    }
    function categoryName(field) {
        return profile.commandLabels?.[field] ?? (field.startsWith("cmdColor:@") ? "Detached category" : field.slice(9));
    }
    function commandFields(values) {
        return game ? Object.keys(values)
            .filter(k => k.startsWith("cmd:") || (k.startsWith("cmd@") && k in profile.commands))
            .sort((a,b) => commandName(a).localeCompare(commandName(b))) : [];
    }
    readonly property var gameCommands: commandFields(edits)
    // Commands belong to keyboards. A mouse can copy their resolved keys
    // without acquiring their lighting, overrides or panel locks.
    function commandSources() {
        if (!game) return [];
        if (selectedDevice.page === 0) return [{values: edits, name: ""}];
        const sources = [];
        for (const device of roster) {
            if (device.page !== 0 || !device.uid) continue;
            const values = Object.assign({}, profile.commands, forDevice(profile.base, device.uid),
                                          forDevice(overrides, device.uid));
            sources.push({values, name: unitName(device.uid, true)});
        }
        return sources.length ? sources : [{values: profile.commands, name: ""}];
    }
    readonly property var vizNames: ({
        vizMode: "Bar colors", vizFixed: "Fixed bar color", vizLow: "Reactive low color", vizHigh: "Reactive high color",
        vizBase: "Visualizer background", vizPeak: "Peak color", vizPeaks: "Highlight peaks",
        vizManual: "Manual sensitivity", vizBoost: "Intensity", vizSmooth: "Smooth bars",
        vizAuto: "Auto sensitivity", vizThreshold: "Peak threshold", vizBass: "Bass filter", vizTreble: "Treble filter"
    })
    readonly property var commandColors: Object.keys(profile.commands).filter(k => k.startsWith("cmdColor:")).sort((a,b) => categoryName(a).localeCompare(categoryName(b)))
    function commandColorField(field) {
        return "cmdColor:" + (profile.categories?.[field] ?? "Custom");
    }
    function commandCategory(field) {
        return categoryName(commandColorField(field));
    }
    readonly property var byKey: {
        const result = {};
        for (const field of gameCommands) {
            if (typeof edits[field] !== "string" || !edits[field])
                continue;
            for (const code of edits[field].split("+"))
                result[code] = (result[code] ?? []).concat(commandName(field));
        }
        return result;
    }
    readonly property var channels: ["FL", "FR", "FC", "LFE", "RL", "RR", "SL", "SR"]
    readonly property var speakers: ["Front left", "Front right", "Center", "Subwoofer", "Rear left", "Rear right", "Side left", "Side right"]
    readonly property var frequencies: [80, 240, 750, 2200, 6600]
    readonly property var voiceFields: {
        const fields = {voiceBypass: {title: "Bypass processing", toggle: true}};
        for (const stage of host.voiceStages) {
            fields[stage.key] = {title: stage.name, toggle: true};
            for (const control of stage.controls)
                fields[control.key] = {title: stage.name + " · " + control.label, divisor: control.divisor, unit: control.unit, choices: control.choices, from: control.from};
        }
        return fields;
    }
    readonly property var voiceSettings: {
        const values = {};
        for (const key in voiceFields)
            values[key] = edits[key];
        return values;
    }
    function voiceBank(effects) {
        const bank = {};
        for (const key in voiceSettings)
            if (key !== "voiceBypass" && key.startsWith("voiceFx") === effects)
                bank[key] = voiceSettings[key];
        return bank;
    }
    function modeLabel(value) {
        return value.charAt(0).toUpperCase() + value.slice(1);
    }
    readonly property var eventFields: Object.keys(eventNames)
    // Use the services offered by this attachment. A saved unit can
    // still expose its editable panels while disconnected.
    readonly property var deviceFields: {
        const fields = [];
        for (const panel of panels)
            fields.push(...fieldsFor(panel.id));
        return fields;
    }
    function fieldsFor(panel) {
        switch (panel) {
        case "lighting":
            return ["brightness", "baseColor", "typing", "restColor", "echoColor", "fade",
                    "typingRippleRest", "typingRipplePress", "typingRippleFade", "pattern", "period",
                    "saturation", "patternColor", "reverse", "waveDirection", "skyColor", "starColor",
                    "starPeriod", "stars", "rippleColor", "ripplePeriod",
                    ...(pattern === "screen" ? ["sampler", "screenBoost", "screenSmooth"] : []),
                    ...(pattern === "audio" ? Object.keys(vizNames) : []), ...eventFields,
                    ...(game ? ["commandLighting", ...commandColors] : []),
                    ...groups.map((g, i) => "g:" + i), ...(key ? ["k:" + key] : [])];
        case "gameMode":
            return Object.keys(edits).filter(k => k.startsWith("block:")).sort();
        case "assignments":
            return ["sharedKeyShift", ...Object.keys(edits).filter(k => k.startsWith("assign:") || k.startsWith("layer:F"))];
        case "sensitivity": return ["dpi"];
        case "rate": return ["rate"];
        case "buttons":
            return ["sharedButtonShift", ...profile.mouseFields, ...profile.mouseFields.map(k => "layer:" + k)];
        case "surround": return ["spatial", "surroundRoom", "stereoStage", "level", ...channels.map(ch => "trim" + ch)];
        case "eq": return frequencies.map(hz => "eq" + hz);
        case "voice": return Object.keys(voiceFields);
        default: return [];
        }
    }
    function inherited(name, uid = selectedDevice.uid) {
        if (name === "syncLighting")
            return undefined;
        const prefix = uid + "/";
        const from = profile.base;
        if (["echoColor", "restColor", "typingRippleRest", "typingRipplePress"].includes(name) || name.startsWith("k:") || name.startsWith("g:")) {
            const palette = uid === selectedDevice.uid ? resolved : host.keyPalette(forDevice(from, uid), forDevice(overrides, uid), profile.commands, profile.categories);
            return palette.inherited[name] ?? palette.background;
        }
        if (name.startsWith("block:"))
            return from[prefix + name] ?? false;
        return from[prefix + name] ?? profile.values[name];
    }
    function sourceHint(name, uid = selectedDevice.uid) {
        if (name === "syncLighting")
            return "Unlink this keyboard. Keep its current effect.";
        if (shares(name, uid))
            return "Shared with the lighting group. Resetting this setting unlinks this keyboard.";
        const owner = lockOwner(name, uid);
        return (owner ? "Edits apply to " + owner + " across all profiles. " : "") + fieldHint(name, uid);
    }
    function fieldHint(name, uid) {
        const value = inherited(name, uid);
        const own = (uid + "/" + name) in overrides;
        if (value === undefined)
            return own ? "Remove this override." : "No value available.";
        let origin = name in profile.commandLabels ? "the imported catalog" : defaults || name.startsWith("cmd:") || name in profile.commands || name in eventNames ? "the built-in setting" : "Defaults";
        if (name.startsWith("k:") || name.startsWith("g:")) {
            const prefix = uid + "/";
            const index = name.startsWith("k:") ? commands(name.slice(2))[0]?.group : undefined;
            const palette = uid === selectedDevice.uid ? resolved : host.keyPalette(forDevice(profile.base, uid), forDevice(overrides, uid), profile.commands, profile.categories);
            const groupId = prefix + "g:" + index;
            if (palette.categories[name])
                origin = categoryName("cmdColor:" + palette.categories[name]) + " command lighting";
            else if (index !== undefined && groupId in overrides)
                origin = groups[index];
            else if ((prefix + name) in profile.base)
                origin = "Defaults";
            else if (index !== undefined && groupId in profile.base)
                origin = groups[index] + " in Defaults";
            else
                origin = "the background";
        }
        if ((name === "restColor" || name === "typingRippleRest") && !((uid + "/" + name) in profile.base))
            origin = "the background";
        if ((name === "echoColor" || name === "typingRipplePress") && !((uid + "/" + name) in profile.base))
            origin = "the built-in press color (red on cyan, cyan otherwise)";
        if (!own)
            return title(name) + " follows " + origin + " · " + format(name, value);
        return "Restore " + format(name, value) + (name === "dpi" ? " including the linked stages" : "") + " and follow " + origin + ".";
    }
    function equal(a, b) {
        if (a === b)
            return true;
        if (a?.type === "macroLink" && b?.type === "macroLink")
            return a.id === b.id && a.library === b.library;
        if ((a?.type === "animation" && b?.type === "animation") || (a?.regions && b?.regions))
            return host.sameObject(a, b);
        if (a?.type === "macro" && b?.type === "macro")
            return host.sameMacro(a, b);
        if (a?.levels && b?.levels)
            return a.defaultDpi === b.defaultDpi && a.shiftDpi === b.shiftDpi && a.levels.join(",") === b.levels.join(",");
        return false;
    }
    function definition(value) {
        return value?.type === "macroLink" ? profile.macros?.[value.library + "/" + value.id] : value;
    }
    function actionLabel(value) {
        if (typeof value === "string" && value.startsWith("launch:"))
            return profile.shortcuts?.[value] ?? "Missing shortcut";
        if (value?.type === "macroLink")
            return definition(value)?.name ?? "Missing macro";
        return host.actionLabel(value);
    }
    function libraryChanged(removed = null) {
        if (removed) {
            const refersToRemoved = value => equal(removed, value) || (value?.type === "macro" &&
                ["press", "hold", "release"].some(lane => value[lane].some(step => step.action === removed)));
            const next = {};
            for (const key in histories)
                next[key] = histories[key].filter(entry => !partsOf(entry).some(part =>
                    [part.previous, part.next].some(map => Object.values(map).some(refersToRemoved))));
            histories = next;
        }
        refreshFields();
    }
    function source(name, uid = selectedDevice.uid) {
        if (lockOwner(name, uid))
            return "Locked";
        if (shares(name, uid))
            return "Synced";
        const id = uid + "/" + name;
        if (!(id in overrides))
            return defaults ? "Built-in" : "Inherited";
        return equal(overrides[id], inherited(name, uid)) ? "Kept" : "Custom";
    }
    function buttonName(field, withLocation = false) {
        const name = profile.mouseLabels[field] ?? field.toUpperCase();
        const location = withLocation && profile.mouseLocations[field];
        return location ? name + " · " + location : name;
    }
    function scrollInput(field) {
        return field === "scrollUp" || field === "scrollDown";
    }
    function title(name) {
        if (name === "sharedKeyShift" || name === "sharedButtonShift") return "Shared G-Shift";
        if (name === "syncLighting") return "Lighting sync";
        if (name.startsWith("voice") && name in voiceFields)
            return voiceFields[name].title;
        if (name.startsWith("assign:"))
            return name.slice(7) + " action";
        if (name.startsWith("layer:"))
            return "G-Shift · " + buttonName(name.slice(6));
        if (name.startsWith("block:"))
            return "Game Mode · " + Legends.title(name.slice(6));
        if (name in vizNames)
            return vizNames[name];
        if (name === "surroundRoom")
            return "Multichannel room";
        if (name === "stereoStage")
            return "Stereo stage";
        if (name === "frameBrush")
            return "Animation brush";
        if (name === "macroColor")
            return "Macro label";
        if (name === "idleColor")
            return "Inactivity color";
        if (name === "commandLighting")
            return "Command lighting";
        if (name.startsWith("cmdColor:"))
            return categoryName(name) + " command color";
        if (name.startsWith("trim"))
            return speakers[channels.indexOf(name.slice(4))] + " level";
        if (name.startsWith("eq"))
            return name.slice(2) + " Hz";
        if (name.startsWith("cmd:") || name.startsWith("cmd@"))
            return commandName(name) + " keys";
        if (name in eventNames)
            return eventNames[name];
        if (profile.mouseFields.includes(name))
            return buttonName(name) + " action";
        if (name.startsWith("k:"))
            return "Key " + name.slice(2);
        if (name.startsWith("g:"))
            return groups[Number(name.slice(2))];
        return ({sampler: "Screen regions", screenBoost: "Color boost", screenSmooth: "Smoothing", rate: "Report rate", dpi: "DPI stages", spatial: "Playback", level: "Test level", brightness: "Brightness", typing: "On press", fade: "Echo fade", echoColor: "Echo press", restColor: "Echo background", typingRippleRest: "Typing Ripple background", typingRipplePress: "Typing Ripple press", typingRippleFade: "Typing Ripple duration", baseColor: "Background", pattern: "Lighting effect", patternColor: "Effect color", period: "Cycle time", saturation: "Saturation", stars: "Star count", skyColor: "Sky color", starColor: "Star color", starPeriod: "Star fade", ripplePeriod: "Ripple interval", rippleColor: "Ripple background", reverse: "Cycle order", waveDirection: "Wave direction"})[name] ?? name;
    }
    function format(name, value) {
        if (name === "sharedKeyShift" || name === "sharedButtonShift") return value ? "All active devices" : "This device only";
        if (name === "syncLighting") return "Synced";
        if (name.startsWith("voice") && name in voiceFields) {
            const field = voiceFields[name];
            if (field.choices?.length)
                return field.choices[value - field.from] ?? "Unknown";
            return field.toggle ? (value ? "On" : "Off") : (value / field.divisor) + field.unit;
        }
        if (name.startsWith("block:"))
            return value ? "Blocked" : "Allowed";
        if (name in vizNames)
            return typeof value === "boolean" ? (value ? "On" : "Off") : typeof value === "number" ? value + "%" : String(value).toUpperCase();
        if (name === "sampler")
            return value?.regions && value?.keys ? value.regions.length + " regions · " + Object.keys(value.keys).length + " keys" : "Invalid regions";
        if (name === "screenBoost")
            return value + "%";
        if (name === "screenSmooth")
            return value ? "On" : "Off";
        if (name === "pattern" && value === "keyboardRipple")
            return "Keyboard ripple";
        if (name === "pattern" && value === "screen")
            return "Screen sampler";
        if (name === "pattern" && value === "audio")
            return "Audio visualizer";
        if (name === "commandLighting")
            return value ? "On" : "Off";
        if (name.startsWith("trim"))
            return value + "%";
        if (name.startsWith("eq"))
            return (value > 0 ? "+" : "") + value + " dB";
        if (name.startsWith("cmd:") || name.startsWith("cmd@"))
            return value ? String(value).split("+").join(" + ") : "Unbound";
        if (name in eventNames)
            return typeof value === "boolean" ? (value ? "On" : "Off") : typeof value === "number" ? value + "%" : String(value).toUpperCase();
        if (profile.mouseFields.includes(name) || name.startsWith("assign:") || name.startsWith("layer:"))
            return value?.type === "macroLink" ? "Linked · " + actionLabel(value) : actionLabel(value);
        if (name === "dpi")
            return value.defaultDpi + " DPI · Shift " + value.shiftDpi;
        if (name === "spatial")
            return value ? "Spatial" : "Stereo";
        if (name in profile.listeningModes)
            return profile.listeningModes[name].includes(value) ? modeLabel(value) : "Unknown";
        if (name === "waveDirection")
            return waveLabels[value] ?? "Unknown";
        if (name === "reverse")
            return value ? "Reverse" : "Forward";
        if (name === "pattern" && typeof value !== "string")
            return value?.frames ? value.frames.length + (value.frames.length === 1 ? " frame · " : " frames · ")
                + value.speed + " ms · " + value.direction : "Invalid animation";
        if (name === "typing" || name === "pattern")
            return value[0].toUpperCase() + value.slice(1);
        return String(value).toUpperCase() + (({level: "%", brightness: "%", saturation: "%", fade: " ms", typingRippleFade: " ms", period: " ms", starPeriod: " ms", ripplePeriod: " ms", rate: " Hz"})[name] ?? "");
    }
    function keep(name) {
        if (!defaults && !(name in local)) {
            const value = definition(inherited(name));
            if (value !== undefined)
                replace(Object.assign({}, overrides, { [selectedDevice.uid + "/" + name]: value }));
        }
    }
    function clearField(id) {
        if (!(id in overrides))
            return;
        const next = Object.assign({}, overrides);
        delete next[id];
        return replace(next);
    }
    function forDevice(values, uid) {
        const subset = {}, prefix = uid + "/";
        for (const name in values)
            if (name.startsWith(prefix))
                subset[name.slice(prefix.length)] = values[name];
        return subset;
    }
    property var histories: ({})
    property int group: -1
    property string key: groups.length ? "" : "W"
    property string hover: ""
    readonly property bool saved: profile.valid
    readonly property var history: histories[current] || []
    readonly property var lastEdit: history[history.length - 1]
    readonly property string undoHint: !lastEdit ? "No changes to undo"
        : lastEdit.parts ? "Undo the Profile Cycle assignment across " + lastEdit.parts.length + " profiles"
        : "Undo the last change to " + host.titles[lastEdit.owner]

    function canUndoPanel(owner, prefix) {
        // Grouped assignments store their deltas on the individual parts.
        // Only a single edit entirely within this panel belongs to its Undo.
        if (!lastEdit || lastEdit.parts || host.titles[lastEdit.owner] !== owner)
            return false;
        const fields = Object.keys(lastEdit.previous).concat(Object.keys(lastEdit.next));
        return fields.length > 0 && fields.every(key => key.startsWith(prefix));
    }
    readonly property string label: key || profile.groups[group] || "Background"
    readonly property var groups: profile.groups
    readonly property var palettes: ({
        "G Signature": ["#ff009e", "#0bc7fd", "#fd89a9", "#83e6eb"],
        "Vibrant": ["#f82f25", "#00a9e0", "#6aff00", "#8d40ff", "#fd7600", "#7ed321", "#f8e71c"],
        "Pastel": ["#a2e773", "#f9c55f", "#ff9645", "#8eaafb", "#ff8183", "#e17cff", "#8be9d7"],
        "Mono": ["#404040", "#808080", "#bfbfbf", "#ffffff"]
    })
    readonly property var palette: palettes[host.paletteName] ?? palettes.Vibrant
    readonly property string paletteBlock: host.settingsReady ? ""
        : host.loading ? "Loading saved colors…"
        : host.saveFailed ? "Retry the failed save before changing palettes."
        : "Check the settings file before changing palettes."
    readonly property var painted: Object.keys(local).filter(k => k.startsWith("k:") || k.startsWith("g:"))
    readonly property var keyEdits: painted.filter(k => k.startsWith("k:"))
    property var selection: []
    function selectKeys(codes) {
        selection = codes;
        key = codes[0] ?? "";
        group = -1;
    }
    function localPaint() {
        const paint = {};
        for (const field of painted)
            paint[field] = local[field];
        return paint;
    }
    function loadPaint(paint) {
        const next = Object.assign({}, overrides);
        const prefix = selectedDevice.uid + "/";
        for (const field of painted)
            delete next[prefix + field];
        for (const name in paint)
            next[prefix + name] = paint[name];
        if (painted.length !== Object.keys(paint).length || painted.some(k => local[k] !== paint[k])) {
            if (!replace(next))
                return false;
            applyOutput("lighting");
        }
        pick(-1);
        return true;
    }
    function clearFields(targets) {
        const next = Object.assign({}, overrides);
        for (const field of targets)
            delete next[selectedDevice.uid + "/" + field];
        if (Object.keys(next).length !== Object.keys(overrides).length)
            replace(next);
    }
    function paintKeys(codes, color) {
        const next = Object.assign({}, overrides);
        let changed = false;
        for (const code of codes) {
            const name = "k:" + code, id = selectedDevice.uid + "/" + name;
            // Repainting an unchanged key must preserve an explicit Keep,
            // just as a single-key edit does.
            if (equal(color, next[id])) continue;
            if (equal(color, inherited(name)))
                delete next[id];
            else
                next[id] = color;
            if (next[id] !== local[name]) changed = true;
        }
        if (!changed)
            return true;
        if (!replace(next))
            return false;
        applyOutput("lighting");
        return true;
    }
    readonly property int intensity: edits.brightness
    readonly property string selected: key ? keyColor(key) : groupColor(group)

    function groupColor(n) {
        return resolved.colors["g:" + n] ?? resolved.background;
    }
    function commands(code) {
        return profile.keys[code] || [];
    }
    function keyColor(code) {
        return resolved.colors["k:" + code] ?? resolved.background;
    }
    // Count addressable lamps using the edited design, independent of
    // brightness, transient key flashes and the active hardware profile.
    function colorsByKey(frame) {
        const buckets = new Map();
        for (const lamp of lamps) {
            const code = lamp.code;
            const value = (frame ? frame.keys?.[code] ?? frame.color : keyColor(code)).toLowerCase();
            if (!buckets.has(value)) buckets.set(value, { hex: value, keys: [], order: buckets.size });
            buckets.get(value).keys.push(code);
        }
        return Array.from(buckets.values()).sort((a, b) => b.keys.length - a.keys.length || a.order - b.order);
    }
    function refreshFields() {
        profile = host.load(current);
        overrides = profile.effective;
        stored = profile.edits;
    }
    function reloadProfile(n) {
        current = n;
        refreshFields();
        pick(-1);
        hover = "";
    }
    function followRename(index, previous) {
        const title = host.titles[index];
        if (previous === title)
            return;
        // Profile Cycle checks every target's index and title on Undo.
        // A sibling can be renamed while its gesture lives in another view.
        const renamed = part => part.owner === index && part.title === previous;
        const updated = {};
        for (const view in histories) {
            updated[view] = histories[view].map(record => {
                if (!record.parts?.some(renamed))
                    return record;
                return Object.assign({}, record, {
                    game: record.game === previous ? title : record.game,
                    parts: record.parts.map(part => renamed(part) ? Object.assign({}, part, { title }) : part)
                });
            });
        }
        histories = updated;
    }
    function removeProfile() {
        if (!game || !host.removeGame(current))
            return false;
        // Removing an entry changes the indices of every later history.
        histories = {};
        reloadProfile(host.desktop);
        return true;
    }
    function choose(n) {
        if (n === current || n < 0 || n >= host.titles.length)
            return;
        if (!host.remember(n))
            return;
        reloadProfile(n);
    }
    function pick(n) {
        group = n;
        key = "";
        selection = [];
    }
    function select(code, toggle = false, add = false) {
        if (toggle && selection.includes(code))
            selectKeys(selection.filter(c => c !== code));
        else if (!toggle && !add)
            selectKeys([code]);
        else if (!selection.includes(code))
            selectKeys(selection.concat(code));
    }
    function replace(next, raw = false) {
        if (!saved)
            return;
        const record = host.storeEdit(current, raw ? stored : overrides, next, raw);
        if (record.owner === undefined)
            return;
        rememberEdit(record, next, raw);
        return true;
    }
    function restoreBackup(entry, expected) {
        if (!saved || !entry.own)
            return false;
        const record = host.restoreBackup(current, entry.id, entry.revision, expected);
        if (record.unchanged)
            return true;
        if (record.owner === undefined)
            return false;
        rememberEdit(record, null, true);
        pick(-1);
        return true;
    }
    function partsOf(record) {
        return record.parts ?? [record];
    }
    function overlaps(a, b) {
        return a.owner === b.owner && Object.keys(a.previous).concat(Object.keys(a.next))
            .some(k => k in b.previous || k in b.next);
    }
    function rememberEdit(record, next, raw, viewIndex = current) {
        // Other views may have edited this same source. Keep independent
        // undo steps, but never reverse a newer change from another profile.
        const updated = Object.assign({}, histories);
        const touched = partsOf(record);
        for (const view in updated) {
            if (Number(view) !== viewIndex)
                updated[view] = updated[view].filter(r => !partsOf(r).some(a => touched.some(b => overlaps(a, b))));
        }
        updated[viewIndex] = (updated[viewIndex] ?? []).slice(-31).concat([record]);
        histories = updated;
        if (raw || record.refresh || Object.values(record.next).some(value => value?.type === "macroLink" ||
            (typeof value === "string" && value.startsWith("launch:")))) {
            refreshFields();
            return;
        }
        overrides = next;
        if (record.owner === current) {
            const own = Object.assign({}, stored);
            for (const key in record.previous)
                delete own[key];
            stored = Object.assign(own, record.next);
        }
    }
    function clearStored(keys) {
        // Changes always targets the profile being edited. Never resolve
        // through the lock owner when removing a hidden override.
        const own = Object.assign({}, stored);
        for (const key of keys)
            delete own[key];
        return replace(own, true);
    }
    function applyOutput(mode) {
        if (saved && !host.demo)
            host.requestProfileOutput(current, selectedDevice.uid, mode);
    }
    function change(name, value) {
        const id = selectedDevice.uid + "/" + name;
        if (value === undefined || (!shares(name) && equal(value, inherited(name)))) {
            // Keeping an equal value requires an explicit action in the inspector.
            if ((value === undefined || !equal(value, overrides[id])) && id in overrides && !clearField(id))
                return false;
        } else if (!equal(value, overrides[id]) && !replace(Object.assign({}, overrides, { [id]: value }))) {
            return false;
        }
        // Selecting an already saved effect also works after revoking access.
        if (value === undefined)
            return true;
        if (name === "typing") {
            if (value === "echo" || value === "ripple")
                applyOutput("typing");
        } else if (name === "dpi") {
            applyOutput("dpi");
        } else if (host.panelFor(name) === "lighting") {
            applyOutput("lighting");
        }
        return true;
    }
    function equalize(gains) {
        const values = {};
        for (let i = 0; i < frequencies.length; i++)
            values["eq" + frequencies[i]] = gains?.[i];
        applyFields(values);
    }
    // Copying settings into a profile does not grant control of a device.
    function applyFields(values) {
        const next = Object.assign({}, overrides);
        for (const name in values) {
            const value = values[name], id = selectedDevice.uid + "/" + name;
            if (value === undefined || value === inherited(name)) {
                if (value === undefined || next[id] !== value)
                    delete next[id];
            } else
                next[id] = value;
        }
        const changed = Object.keys(values).filter(name => next[selectedDevice.uid + "/" + name] !== local[name]);
        return !changed.length || replace(next);
    }
    function applyTypingColors() {
        if (edits.typing === "off")
            return;
        const next = Object.assign({}, overrides);
        const prefix = selectedDevice.uid + "/";
        for (const [name, color] of [[typingBackground, "#ff0000"], [typingPress, "#00ffff"]]) {
            const id = prefix + name;
            // Resolve the press against the new red background, not the previous color.
            const fallback = name === typingBackground ? inherited(name) : defaultsForUnit[name] ?? profile.values[name];
            if (color === fallback)
                delete next[id];
            else
                next[id] = color;
        }
        if ((next[prefix + typingBackground] !== local[typingBackground] || next[prefix + typingPress] !== local[typingPress]) && replace(next))
            applyOutput("lighting");
    }
    function paint(color) {
        if (selection.length > 1)
            paintKeys(selection, color);
        else
            change(colorField, color);
    }
    function undo() {
        if (!history.length)
            return;
        const record = history[history.length - 1];
        const success = record.parts ? host.applyCycle(record, true)
            : host.undoEdit(record.owner, record.next, record.previous);
        if (!success) {
            refreshFields();
            return;
        }
        histories = Object.assign({}, histories, {
            [current]: history.slice(0, -1)
        });
        refreshFields();
    }
}

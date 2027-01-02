.pragma library

// Build each index once in Session. Ancestors are the union of their
// descendants, so removing one leaf never clears an unrelated sibling.
function add(index, uid, branch) {
    const prefix = uid + "/";
    while (true) {
        if (index[prefix + branch]) return;
        index[prefix + branch] = true;
        if (!branch) return;
        const slash = branch.lastIndexOf("/");
        branch = slash < 0 ? "" : branch.slice(0, slash);
    }
}

function lighting(name, value) {
    if (name === "typing") return "typing/" + value;
    if (["restColor", "echoColor", "fade"].includes(name)) return "typing/echo";
    if (name.startsWith("typingRipple")) return "typing/ripple";
    if (name === "baseColor" || name.startsWith("g:") || name.startsWith("k:"))
        return "groups/" + name;
    if (name === "brightness") return "brightness";
    if (name === "pattern") return "patterns/" + (typeof value === "string" ? value : "animation");
    if (name === "vizMode") return "patterns/audio/bars/" + value;
    if (name === "vizFixed") return "patterns/audio/bars/fixed";
    if (name === "vizLow" || name === "vizHigh") return "patterns/audio/bars/reactive";
    if (name === "vizAuto" || name === "vizManual") return "patterns/audio/gain";
    if (name === "vizBass" || name === "vizTreble") return "patterns/audio/eq";
    if (name === "vizPeaks" || name === "vizPeak" || name === "vizThreshold") return "patterns/audio/peak";
    if (name.startsWith("viz")) return "patterns/audio/bars";
    if (["sampler", "screenBoost", "screenSmooth"].includes(name)) return "patterns/screen";
    if (["stars", "skyColor", "starColor", "starPeriod"].includes(name)) return "patterns/starlight";
    if (name === "rippleColor" || name === "ripplePeriod") return "patterns/keyboardRipple";
    if (name === "waveDirection") return "patterns/wave";
    if (name === "reverse") return "patterns/cycle";
    return "patterns/" + name;
}

function binding(mouse, name) {
    const root = mouse ? "buttons" : "groups/assignments";
    if (name === "sharedButtonShift" || name === "sharedKeyShift") return root + "/shared";
    const layer = name.startsWith("layer:") ? "shifted" : "primary";
    return root + "/" + layer + "/" + name.slice(name.indexOf(":") + 1);
}

function voiceBranch(name) {
    if (name === "voiceBypass") return "headsetMic";
    return "headsetMic/" + (name.startsWith("voiceFx") ? "effects/" : "cleanup/") + name;
}

function listeningBranch(name) {
    if (name.startsWith("eq")) return "equalizer";
    if (name.startsWith("trim")) return "speakerLevels";
    return name === "surroundRoom" || name === "stereoStage" ? "listen/speakerModes" : "listen";
}

function custom(stored, host, eventNames, stages) {
    const tree = {};
    const voice = {};
    for (const stage of stages) {
        const branch = voiceBranch(stage.key);
        voice[stage.key] = branch;
        for (const control of stage.controls) voice[control.key] = branch;
    }
    // Use the local fields even while another profile owns a panel lock.
    for (const key in stored) {
        const slash = key.indexOf("/");
        if (slash <= 0) continue;
        const uid = key.slice(0, slash);
        const name = key.slice(slash + 1);
        const value = stored[key];
        let branch;
        // Inspector groups use the storage schema. Instrument sections can
        // span several groups, or expose one group in multiple places.
        const panel = host.panelFor(name);
        add(tree, uid, "panels/" + (panel || "other"));
        switch (panel) {
        case "lighting": branch = lighting(name, value); break;
        case "gameMode": branch = "groups/gameMode"; break;
        case "assignments": branch = binding(false, name); break;
        case "buttons": branch = binding(true, name); break;
        case "sensitivity": case "rate": branch = "dpi/" + name; break;
        case "surround": case "eq": branch = listeningBranch(name); break;
        case "voice": branch = voice[name] || "headsetMic"; break;
        default:
            if (name in eventNames) branch = "groups/gameLighting";
            else if (name === "commandLighting" || name.startsWith("cmd:") ||
                     name.startsWith("cmdColor:") || name.startsWith("cmd@"))
                branch = "groups/commands";
            else continue;
        }
        add(tree, uid, branch);
        // A retained parameter belongs on every choice that exposes it,
        // even when a different effect is selected.
        if (name === "period")
            for (const id of ["breathe", "cycle", "wave", "dual", "scanner"]) add(tree, uid, "patterns/" + id);
        if (name === "saturation")
            for (const id of ["wave", "cycle"]) add(tree, uid, "patterns/" + id);
        if (name === "patternColor")
            for (const id of ["dual", "scanner"]) add(tree, uid, "patterns/" + id);
    }
    return tree;
}

// Reports from older residents may lack a profile. If supplied, the name
// must match for both the activity lamps and controls using that report.
function currentOutput(output, active) {
    return output.outputProfile === undefined || output.outputProfile === active;
}

function activity(output, roster, connected, active) {
    const tree = {};
    if (!connected || !currentOutput(output, active))
        return tree;
    for (const device of roster) {
        if (!device.online || device.provisional || device.unconfirmed || device.rememberedOnly) continue;
        const uid = device.uid;
        const read = name => output[uid + "/" + name];
        const mark = branch => add(tree, uid, branch);
        const panel = id => {
            mark("panels/" + id);
            // A physical switch or idle-power state is useful on the
            // device itself, but cannot confirm this profile's output.
            if (id !== "gameMode") tree.profileOutput = true;
        };
        // Record only settings confirmed by the worker. A whole service
        // being ready is insufficient evidence about any particular child.
        const applied = (id, name) => {
            panel(id);
            tree[uid + "/fields/" + name] = true;
        };
        // Independent hardware and microphone reports can survive a failure
        // of lighting or playback on the same device.
        if (read("switch") === "On" && (!output.supportsModeWatch || read("switchWatch"))
            && !read("checkError") && !read("checking")) {
            panel("gameMode");
            mark("groups/gameMode");
        }
        if (output.voiceOwner === uid && read("voiceInUse") && !read("voiceError")) {
            panel("voice");
            mark("headsetMic");
            for (const stage of read("voiceStages") ?? []) {
                applied("voice", stage);
                mark(voiceBranch(stage));
            }
        }
        if (read("waitingForKeyboard")) continue;
        if (read("rowActive") && output.unlocked && !read("actionError")) {
            panel("assignments");
            mark("groups/assignments");
            if (read("acceptsSharedShift")) {
                applied("assignments", "sharedKeyShift");
                mark("groups/assignments/shared");
            }
        }
        if (!read("enabled") || read("busy") || read("error") || read("waitingForMouse"))
            continue;
        if (read("appliedDpi") > 0) {
            applied("sensitivity", "dpi");
            mark("dpi/dpi");
        }
        if (read("software")) {
            if (read("appliedRate") > 0) {
                applied("rate", "rate");
                mark("dpi/rate");
            }
            if (read("buttonsActive") && output.unlocked && !read("actionError")) {
                panel("buttons");
                mark("buttons");
                if (read("acceptsSharedShift")) {
                    applied("buttons", "sharedButtonShift");
                    mark("buttons/shared");
                }
            }
        }
        if (read("audio") && read("serial") > 0 && !read("bypass")) {
            mark("listen");
            tree.profileOutput = true;
            for (const stage of read("listeningStages") ?? []) {
                applied(stage.startsWith("eq") ? "eq" : "surround", stage);
                mark(listeningBranch(stage));
            }
        }
        if (read("powerActive")) {
            mark("power");
            continue;
        }
        const pattern = read("appliedPattern");
        if (!pattern) continue;
        if (read("gameLighting") && output.gameSource) {
            panel("other");
            mark("groups/gameLighting/" + output.gameSource);
        } else if ((pattern !== "screen" || read("screenActive")) &&
                   (pattern !== "audio" || read("audioActive"))) {
            applied("lighting", "pattern");
            mark("patterns/" + pattern);
            if (pattern === "screen") {
                applied("lighting", "sampler");
                if (read("screenSmooth")) applied("lighting", "screenSmooth");
                if (read("screenBoost")) applied("lighting", "screenBoost");
            }
            if (pattern === "audio") {
                // The active owner and mode can differ from the edited profile.
                for (const field of read("audioFields") ?? []) {
                    applied("lighting", field);
                    mark(lighting(field, read("audioMode")));
                }
            }
            if (read("syncActive")) {
                applied("lighting", "syncLighting");
                mark("patterns/syncLighting");
            }
        }
        if (read("paintActive")) {
            panel("lighting");
            mark("groups");
        }
        if (read("listening") && output.unlocked && ["echo", "ripple"].includes(read("mode"))) {
            applied("lighting", "typing");
            mark("typing/" + read("mode"));
        }
    }
    // Resolve held selectors after validating every route. A source may
    // follow its receiver in the roster, or disappear before the report.
    const holders = output.shiftHolders;
    if (holders?.length) {
        const held = holders.filter(id => tree[id + "/panels/assignments"] || tree[id + "/panels/buttons"]);
        if (held.length) {
            for (const {uid} of roster) {
                const root = tree[uid + "/panels/assignments"] ? "groups/assignments" : "buttons";
                if (held.includes(uid) || tree[uid + "/" + root + "/shared"])
                    add(tree, uid, root + "/shifted");
            }
        }
    }
    return tree;
}

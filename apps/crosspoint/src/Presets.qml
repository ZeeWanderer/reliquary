pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

FloatingPanel {
    id: panel
    required property Session session
    readonly property var host: session.host
    property var macroEditor: null
    readonly property bool macro: !!macroEditor
    property var blockEditor: null
    readonly property bool blocking: !!blockEditor
    property var animationDraft: null
    signal loadedAnimation(var draft)
    signal savedAnimation()
    readonly property bool animation: !!animationDraft
    property bool voice: false
    property bool effects: false
    function openVoice(fx) {
        effects = fx;
        voice = true;
        open();
    }
    onAboutToHide: select("")
    onClosed: {
        voice = false;
        builtIn = false;
    }
    readonly property bool equalizer: !voice && session.selectedDevice.page === 2
    readonly property bool sensitivity: session.selectedDevice.page === 1
    readonly property string family: voice ? (effects ? "voiceEffects" : "voice") : macro ? "macro" : blocking ? "gameMode" : animation ? "animation" : sensitivity ? "dpi" : equalizer ? "eq" : "keys"
    property var collection: ({})
    property bool builtIn: false
    readonly property var source: builtIn ? host.animationTemplates() : collection
    readonly property var names: Object.keys(source)
    readonly property string noun: voice ? (effects ? "effect preset" : "voice preset")
        : macro ? "macro" : blocking ? "Game Mode preset" : animation ? "animation"
        : equalizer ? "curve" : sensitivity ? "DPI set" : "key set"
    readonly property string title: name.text.trim()
    readonly property int count: voice ? host.voiceStages.length : macro ? macroEditor.count
        : blocking ? blockEditor.blocked.length : animation ? animationDraft.frames.length
        : sensitivity ? session.edits.dpi.levels.length : equalizer ? session.frequencies.length : session.painted.length
    readonly property string owner: macro || animation ? "" : blocking ? blockEditor.owner
        : session.lockOwner(sensitivity ? "dpi" : equalizer ? "eq80" : voice ? "voiceBypass" : "pattern") || session.profile.title
    readonly property string heading: voice ? (effects ? "Voice effects" : "Voice cleanup")
        : macro ? "Macro templates   /   " + count + " draft steps"
        : blocking ? "Game Mode presets" : animation ? "Animations   /   " + count + (count === 1 ? " draft frame" : " draft frames")
        : sensitivity ? "DPI sets" : equalizer ? "My EQ curves" : "Key sets"
    property bool ready: false
    property bool loading: false
    property string selected: ""
    property string confirmation: ""
    property string problem: ""
    readonly property bool reviewing: !!confirmation
    readonly property bool failed: host.saveFailed
    readonly property bool writable: !writeBlock && !reviewing
    readonly property bool chosen: !!selected && names.includes(selected)
    readonly property bool canApply: chosen && !reviewing && (macro || animation || (session.saved && host.settingsReady))
    readonly property string writeBlock: loading ? "Waiting for the collection."
        : !ready ? (builtIn ? "Retry loading My animations first." : "Retry loading the collection first.")
        : failed ? "Resolve the save problem and retry." : !host.settingsReady ? "Check the settings first." : ""
    readonly property string chooseFirst: builtIn ? "Select a built-in animation first." : "Select a saved entry first."
    readonly property string emptySource: macro ? "Add a step to the draft first."
        : blocking ? "Block a key first." : animation ? "Add a frame to the draft first."
        : "Paint keys or groups first."
    width: 480
    height: animation ? 493 : 444
    closePolicy: C.Popup.CloseOnPressOutside | (reviewing ? 0 : C.Popup.CloseOnEscape)
    onOpened: {
        readCollection();
        const current = macro ? macroEditor.draft.name : "";
        select(names.includes(current) ? current : "");
        name.text = current;
        name.forceActiveFocus();
        name.selectAll();
    }
    function readCollection() {
        problem = "";
        ready = host.openPresets(family);
        loading = !ready && !host.demo;
        collection = host.presets(family);
    }
    Connections {
        target: panel.host
        function onCollectionReady(loadedFamily, ok) {
            if (!panel.visible || panel.family !== loadedFamily) return;
            panel.loading = false;
            panel.ready = ok;
            panel.collection = panel.host.presets(loadedFamily);
            if (ok && panel.macro && panel.title === panel.macroEditor.draft.name && panel.names.includes(panel.title))
                panel.select(panel.title);
        }
    }
    function select(value) {
        scroll.interrupt();
        selected = value;
        name.text = value;
        confirmation = "";
        problem = "";
        list.currentIndex = names.indexOf(value);
        if (list.currentIndex >= 0)
            list.positionViewAtIndex(list.currentIndex, ListView.Contain);
    }
    function choose(index) {
        if (reviewing || !names.length) return;
        select(names[Math.max(0, Math.min(names.length - 1, index))]);
        list.forceActiveFocus(Qt.TabFocusReason);
    }
    function switchLibrary(factory) {
        if (builtIn === factory || reviewing)
            return;
        builtIn = factory;
        select("");
        scroll.resetPosition();
        if (factory)
            list.forceActiveFocus();
        else
            name.forceActiveFocus();
    }
    function duplicate() {
        if (!writable || !chosen) return;
        const target = builtIn || title === selected ? "" : title;
        const copy = host.duplicatePreset(family, selected, target, builtIn);
        if (!copy) {
            problem = "Couldn’t duplicate this " + noun + ". Choose an unused name.";
            return;
        }
        collection = host.presets(family);
        switchLibrary(false);
        select(copy);
        name.forceActiveFocus();
        name.selectAll();
    }
    function frameColors(frames) {
        const colors = new Set();
        for (const frame of frames) {
            colors.add(frame.color.toLowerCase());
            if (colors.size === 8) break;
            for (const color of Object.values(frame.keys ?? {})) {
                colors.add(color.toLowerCase());
                if (colors.size === 8) return Array.from(colors);
            }
        }
        return Array.from(colors);
    }
    function snapshot() {
        if (macro) {
            const fields = Object.assign({}, macroEditor.draft);
            delete fields.name;
            return fields;
        }
        if (blocking) return blockEditor.snapshot();
        if (animation) return animationDraft;
        if (sensitivity) return session.edits.dpi;
        if (voice) return session.voiceBank(effects);
        if (equalizer) {
            const fields = {};
            for (const hz of session.frequencies)
                fields["eq" + hz] = session.edits["eq" + hz];
            return fields;
        }
        return session.localPaint();
    }
    function review(action) {
        if (!writable || !chosen || builtIn) return;
        problem = "";
        confirmation = action;
        cancelReview.forceActiveFocus(Qt.TabFocusReason);
    }
    function cancel() {
        const replace = confirmation === "Replace";
        confirmation = "";
        (replace ? save : remove).forceActiveFocus(Qt.TabFocusReason);
    }
    function store(action) {
        if (builtIn || !ready || !host.settingsReady) return;
        const destructive = action === "Replace" || action === "Delete";
        if (destructive && (confirmation !== action || !chosen)) return;
        confirmation = "";
        const storing = action === "Save" || action === "Replace";
        const to = action === "Delete" ? "" : title;
        const from = action === "Save" ? "" : selected;
        const index = names.indexOf(selected);
        if (!host.editPreset(family, from, to, storing ? snapshot() : {})) {
            problem = "Couldn’t " + action.toLowerCase() + " this " + noun + ". Check the name and settings.";
            name.forceActiveFocus();
            return;
        }
        collection = host.presets(family);
        select(to || names[Math.min(index, names.length - 1)] || "");
        if (animation && storing)
            savedAnimation();
        if (macro && !macroEditor.draft.name && storing)
            macroEditor.commit({name:to});
        if (destructive)
            (chosen ? list : name).forceActiveFocus(Qt.TabFocusReason);
    }
    function applySelected() {
        if (!canApply) return;
        const preset = source[selected];
        if (macro)
            macroEditor.loadDraft(Object.assign({name:selected}, preset));
        else if (animation)
            loadedAnimation(preset);
        else {
            const ok = blocking ? blockEditor.applyBlocks(preset)
                : sensitivity ? session.change("dpi", preset)
                : voice || equalizer ? session.applyFields(preset)
                : session.loadPaint(preset);
            if (!ok) {
                problem = "Couldn’t apply this " + noun + ". " + (host.error || "Check the profile and try again.");
                return;
            }
        }
        close();
    }
    function details() {
        if (failed) return "Unsaved changes. Check for outside edits or a folder that can’t be written, then retry.";
        if (builtIn && !loading && !ready)
            return "Load a draft here. To save a copy, retry the collection in My animations.";
        if (problem) return problem;
        if (macro) return "Load a copy into the editor. Assigned macros keep their own steps.";
        if (blocking) return "Apply copies the extra blocks. Matching keys follow Defaults. Later preset changes stay separate.";
        if (animation) return (chosen ? session.format("pattern", source[selected]) + "\n" : "")
            + (builtIn ? "Copy saves a new animation. Load draft opens it for editing."
                : "Load draft replaces the editor’s frames. Undo restores them.");
        if (sensitivity) return (chosen ? source[selected].levels.join("  ·  ") + " DPI\n" : "")
            + "Apply changes only DPI stages, default speed and Shift speed.";
        if (voice) return effects ? "Apply changes only voice effects. Cleanup and bypass stay as they are."
            : "Apply changes only voice cleanup. Effects and bypass stay as they are.";
        if (equalizer) return "Apply changes only the five EQ bands. Undo with Ctrl+Z.";
        return "Apply replaces local key and group colors. The background and effects stay as they are. Undo with Ctrl+Z.";
    }
    Connections {
        target: panel.session
        function onSelectedUidChanged() { panel.close(); }
        function onCurrentChanged() { panel.close(); }
    }
    onOwnerChanged: if (visible) close()
    onFailedChanged: if (failed) confirmation = ""
    contentItem: Column {
        spacing: 10
        Keys.onEscapePressed: event => {
            event.accepted = panel.reviewing;
            if (event.accepted) panel.cancel();
        }
        Item {
            width: parent.width
            height: 22
            Ink {
                id: heading
                objectName: "setHeading"
                width: parent.width - (pending.visible ? pending.width + 12 : 0)
                height: parent.height
                text: panel.heading + (panel.owner ? "   /   " + panel.owner : "")
                stamp: true
                Help { text: heading.truncated ? heading.text : "" }
            }
            Ink {
                id: pending
                anchors.right: parent.right
                height: parent.height
                visible: panel.host.saving && !panel.failed
                text: "Saving…"
                display: true
                font.pixelSize: 13
            }
        }
        Row {
            visible: panel.animation
            enabled: !panel.reviewing
            spacing: 8
            Cap {
                objectName: "myAnimations"
                showHint: !panel.reviewing
                text: "My animations"
                hint: "Save this draft or load an animation you saved."
                width: 222
                height: 39
                latched: !panel.builtIn
                onClicked: panel.switchLibrary(false)
            }
            Cap {
                objectName: "builtInAnimations"
                showHint: !panel.reviewing
                text: "Built-in"
                hint: "Start from a built-in animation. All frames are editable in your copy."
                width: 222
                height: 39
                latched: panel.builtIn
                onClicked: panel.switchLibrary(true)
            }
        }
        Row {
            visible: !panel.builtIn
            enabled: !panel.reviewing
            spacing: 8
            C.TextField {
                id: name
                objectName: "setName"
                width: 308
                height: 41
                maximumLength: 64
                color: "#b9f5ea"
                font.family: "Lato"
                font.pixelSize: 16
                placeholderText: "Name this " + panel.noun
                placeholderTextColor: "#90bcb4"
                leftPadding: 12
                selectByMouse: true
                background: Well { radius: 5; base: "#112529" }
                Keys.onDownPressed: panel.choose(Math.max(0, list.currentIndex))
                onTextChanged: {
                    panel.confirmation = "";
                    panel.problem = "";
                }
            }
            Cap {
                id: save
                objectName: "saveSet"
                showHint: !panel.reviewing
                readonly property bool replacing: !!panel.selected && panel.selected === panel.title
                width: 136
                height: 41
                enabled: panel.writable && !!panel.title && panel.count > 0
                text: replacing ? "Replace"
                    : panel.animation || panel.macro ? "Save draft" : "Save current"
                hint: panel.writeBlock || (!panel.count ? panel.emptySource : !panel.title ? "Enter a name first."
                    : panel.macro ? "Save the current draft. Assigned slots keep their current steps."
                    : panel.blocking ? "Store the current extra blocks, including inherited keys."
                    : panel.animation ? "Save the current draft for reuse without changing any profile."
                    : panel.sensitivity ? "Save the current stages, default and Shift speed."
                    : panel.voice ? "Save the current " + (panel.effects ? "voice effects." : "voice cleanup settings.")
                    : panel.equalizer ? "Save all five current levels, including inherited bands."
                    : "Store only this keyboard’s local key and group colors.")
                onClicked: replacing ? panel.review("Replace") : panel.store("Save")
            }
        }
        Well {
            width: parent.width
            height: panel.builtIn ? 242 : 191
            enabled: !panel.reviewing
            base: "#172228"
            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: 7
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                objectName: "setList"
                model: panel.names
                activeFocusOnTab: count > 0
                keyNavigationEnabled: false
                Keys.onPressed: event => {
                    switch (event.key) {
                    case Qt.Key_Home: panel.choose(0); break;
                    case Qt.Key_End: panel.choose(count - 1); break;
                    case Qt.Key_Down: panel.choose(currentIndex + 1); break;
                    case Qt.Key_Up: panel.choose(currentIndex - 1); break;
                    case Qt.Key_Return:
                    case Qt.Key_Enter:
                    case Qt.Key_Space: panel.choose(currentIndex); break;
                    default: return;
                    }
                    event.accepted = true;
                }
                spacing: 3
                delegate: Cap {
                    id: row
                    required property string modelData
                    required property int index
                    objectName: (panel.builtIn ? "template_" : panel.voice ? "voiceSet_" : panel.macro ? "macroSet_" : panel.blocking ? "blockSet_" : panel.animation ? "animationSet_" : panel.sensitivity ? "dpiSet_" : panel.equalizer ? "curve_" : "keySet_") + index
                    width: list.width - scroll.gutter
                    height: 42
                    text: modelData
                    showHint: !panel.reviewing
                    latched: panel.selected === modelData
                    readonly property var saved: panel.source[modelData] ?? {}
                    readonly property var swatches: panel.animation ? panel.frameColors(saved.frames ?? [])
                        : panel.voice || panel.macro || panel.blocking || panel.equalizer || panel.sensitivity ? []
                        : Array.from(new Set(Object.values(saved))).slice(0, 8)
                    hint: panel.macro ? "Select " + modelData + " to load or duplicate." : panel.blocking ? modelData + "\n" + Object.keys(saved).join(", ") : panel.animation ? modelData + " · " + panel.session.format("pattern", saved) : panel.sensitivity && saved.levels ? modelData + "\n" + saved.levels.join("  ·  ") + " DPI\nDefault " + saved.defaultDpi + "   /   Shift " + saved.shiftDpi
                        : "Select " + modelData + " to apply, duplicate, rename or delete."
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        panel.select(modelData);
                        list.forceActiveFocus(Qt.MouseFocusReason);
                    }
                    contentItem: Item {
                        Rectangle {
                            anchors.fill: parent
                            visible: list.activeFocus && list.currentIndex === row.index
                            color: "transparent"
                            border.color: row.latched ? "#71604a" : "#93efda"
                            radius: 3
                        }
                        Ink {
                            x: 10
                            height: parent.height
                            width: parent.width - chips.width - 28
                            text: row.text
                            color: row.ink
                        }
                        Row {
                            id: chips
                            anchors.right: parent.right
                            anchors.rightMargin: 11
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4
                            Ink {
                                visible: panel.voice || panel.macro || panel.blocking || panel.sensitivity || panel.equalizer
                                width: visible ? implicitWidth : 0
                                font.pixelSize: 14
                                color: row.ink
                                text: panel.voice ? panel.host.voiceStages.filter(stage => !!row.saved[stage.key]).length + " active" : panel.macro ? panel.macroEditor.labels[panel.macroEditor.modes.indexOf(row.saved.mode)] ?? "" : panel.blocking ? Object.keys(row.saved).length + " keys" : panel.sensitivity ? "Default " + (row.saved.defaultDpi ?? "") + "   /   Shift " + (row.saved.shiftDpi ?? "")
                                    : visible ? panel.session.frequencies.map(hz => {
                                    const db = panel.collection[row.modelData]?.["eq" + hz] ?? 0;
                                    return (db > 0 ? "+" : "") + db;
                                }).join("   ") + "  dB" : ""
                            }
                            Repeater {
                                model: row.swatches
                                Rectangle {
                                    required property string modelData
                                    color: modelData
                                    width: 16
                                    height: 16
                                    radius: 3
                                    border.color: "#181a1e"
                                }
                            }
                        }
                    }
                }
            }
            ListScroll { id: scroll; view: list }
            Column {
                anchors.centerIn: parent
                width: parent.width - 30
                visible: list.count === 0
                spacing: 10
                Ink {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: panel.loading ? "Loading presets…" : !panel.ready ? "Couldn’t read this collection."
                        : panel.macro ? "Add a step and save a named copy here."
                        : panel.blocking ? "Block a key and name the preset to save it."
                        : panel.animation ? "Name your draft to save it here."
                        : panel.sensitivity ? "Name your current DPI stages to save them here."
                        : panel.voice ? "Name your settings to save them here."
                        : panel.equalizer ? "Name your current EQ to save it here."
                        : "Paint keys or groups, then save a set."
                }
                Cap {
                    objectName: "retrySetLoad"
                    visible: !panel.builtIn && !panel.ready && !panel.loading
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Retry"
                    hint: "Read the collection again. Keep the name and current settings."
                    onClicked: panel.readCollection()
                }
            }
        }
        Item {
            width: parent.width
            visible: !panel.reviewing
            height: 76
            Ink {
                id: detail
                objectName: "setStatus"
                height: parent.height
                width: parent.width - (retry.visible ? 122 : 0)
                wrapMode: Text.Wrap
                text: panel.details()
                font.pixelSize: 14
                color: panel.problem || panel.failed ? "#ffbb91" : "#cfdae0"
                Help { text: detail.truncated ? detail.text : "" }
            }
            Cap {
                id: retry
                objectName: "retrySetSave"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: panel.failed
                text: "Retry save"
                hint: "Retry pending changes. Files changed outside Crosspoint stay protected."
                onClicked: panel.host.retrySave()
            }
        }
        Row {
            visible: !panel.reviewing
            spacing: 7
            Cap {
                objectName: "duplicateSet"
                width: panel.builtIn ? 220 : 90
                enabled: panel.writable && panel.chosen
                text: panel.builtIn ? "Copy to My animations" : "Duplicate"
                hint: panel.writeBlock || (!panel.chosen ? panel.chooseFirst
                    : panel.builtIn ? "Save an editable copy without loading it into your draft."
                    : "Copy the selection without applying it. Enter a new name or let Crosspoint choose one.")
                onClicked: panel.duplicate()
            }
            Cap {
                objectName: "renameSet"
                visible: !panel.builtIn
                text: "Rename"
                hint: panel.writeBlock || (!panel.chosen ? panel.chooseFirst : !enabled ? "Enter a different name first."
                    : "Rename “" + panel.selected + "” to “" + panel.title + "”.")
                width: 76
                enabled: panel.writable && panel.chosen && !!panel.title && panel.selected !== panel.title
                onClicked: panel.store("Rename")
            }
            Cap {
                id: remove
                objectName: "deleteSet"
                visible: !panel.builtIn
                text: "Delete"
                hint: panel.writeBlock || (panel.chosen ? "Review deletion of the saved copy." : panel.chooseFirst)
                width: 109
                enabled: panel.writable && panel.chosen
                onClicked: panel.review("Delete")
            }
            Cap {
                objectName: "closePresets"
                text: "Close"
                width: panel.builtIn ? 90 : 62
                hint: "Close without applying a preset. Saved changes stay in the collection."
                onClicked: panel.close()
            }
            Cap {
                objectName: "applySet"
                text: panel.animation || panel.macro ? "Load draft" : "Apply"
                hint: !enabled ? (panel.builtIn ? panel.chooseFirst : panel.writeBlock || (panel.chosen ? "Save the profile first." : panel.chooseFirst))
                    : panel.owner ? "Apply to " + panel.owner : "Load a copy in the editor."
                width: panel.builtIn ? 128 : 87
                ivory: enabled
                enabled: panel.canApply
                onClicked: panel.applySelected()
            }
        }
        // Both choices occupy the space above the usual action row. A
        // second click after opening or dismissing the review hits no action.
        Column {
            visible: panel.reviewing
            width: parent.width
            spacing: 10
            Ink {
                id: question
                width: parent.width
                height: 30
                text: panel.confirmation + " “" + panel.selected + "”?"
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
                color: "#ffbb91"
                Help { text: question.truncated ? question.text : "" }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                Cap {
                    id: cancelReview
                    objectName: "cancelSetReview"
                    text: "Cancel"
                    hint: "Keep the saved copy and return to the collection."
                    onClicked: panel.cancel()
                }
                Cap {
                    objectName: "confirmSet"
                    enabled: panel.chosen && panel.host.settingsReady
                    width: 140
                    orange: enabled
                    text: "Confirm " + panel.confirmation.toLowerCase()
                    hint: panel.confirmation + " “" + panel.selected + "” permanently."
                    onClicked: panel.store(panel.confirmation)
                }
            }
            Ink {
                width: parent.width
                height: 36
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 14
                text: "Only the saved copy changes. This can’t be undone."
            }
        }
    }
}

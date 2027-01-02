pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Reliquary.Desktop

ApplicationWindow {
    id: win
    readonly property alias hints: tip
    HelpTip {
        id: tip
        frame: win
        scope: saving.visible ? saving.contentItem : win.helpScope
        preferBelow: saving.visible
    }
    readonly property bool sideDock: width >= 1440
    readonly property bool docked: sideDock || height >= 1060
    onDockedChanged: {
        if (docked && summary.showing) {
            summary.item.close();
            Qt.callLater(inspector.focusSection);
        } else if (!docked && inspector.dockFocus) {
            inspector.dockFocus = false;
            Qt.callLater(() => {
                if (!win.popup) strip.focusReview();
            });
        }
    }
    required property var host
    required property QtObject loadingDelay
    readonly property alias editSession: s
    required property var audition
    required property var microphone
    required property int startPage
    readonly property var actionWindow: macros.showing ? macros.item : win
    readonly property Item pickerScope: syncPicker.showing ? syncPicker.item.contentItem
        : launchList.showing ? launchList.item.contentItem
        : mixer.showing ? mixer.item.contentItem : designs.showing ? designs.item.contentItem : null
    readonly property Item helpScope: macros.showing ? null : pickerScope ? pickerScope : macroList.showing ? macroList.item.contentItem : fnRow.showing ? fnRow.item.contentItem : assignments.showing ? assignments.item.helpScope : deviceInfo.showing ? deviceInfo.item.contentItem : stages.showing ? stages.item.contentItem : tester.showing ? tester.item.contentItem : cs.showing ? cs.item.contentItem : consent.showing ? consent.item.contentItem : deviceList.showing ? deviceList.panel.contentItem : games.showing ? games.item.contentItem : route.showing ? route.item.contentItem : summary.showing ? summary.item.contentItem : null
    // Keep the child windows that may initiate Quit in the same set as
    // those we dismiss when closing the editor. Referencing a loader
    // leaves its contents uncreated until the window is first opened.
    readonly property var childWindows: [scriptWindow, macros, sampler, animator, library, commandWindow, prefs, guide]
    // A transient child and its parent can both match a WindowShortcut.
    // Only the focused window may handle Close, fullscreen and navigation.
    readonly property bool toolActive: childWindows.some(panel => panel.showing && panel.item.active)
    readonly property bool editorShortcuts: !popup && !toolActive
    readonly property bool popup: scriptWindow.showing || saving.visible || syncPicker.showing || launchList.showing || macroList.showing || macros.showing || assignments.showing || fnRow.showing || deviceInfo.showing || stages.showing || tester.showing || cs.showing || designs.showing || mixer.showing || consent.showing || deviceList.showing || games.showing || route.showing || summary.showing
    minimumWidth: 990
    minimumHeight: 600
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    background: null
    title: "Crosspoint"
    font.family: "Lato"
    font.pixelSize: 15
    WindowPlacement {
        id: placement
    }
    Component.onCompleted: {
        const area = WindowFit.available(screen);
        placement.open(win, host.demo ? "" : "desk", Qt.size(Math.min(1240, area.width - 44), Math.min(715, area.height - 46)));
    }
    function openProfiles() {
        if (!popup)
            games.get().open();
    }
    function openLibrary(add = false) {
        if (afterLibraryWrite !== "quit") afterLibraryWrite = "";
        const panel = library.get();
        panel.present(add);
        panel.focusSearch();
    }
    function openGuide(context = "") {
        if (!popup)
            guide.get().open(context);
    }
    function openSettings() {
        const panel = prefs.get();
        if (!panel.visible || panel.visibility === Window.Minimized)
            panel.showNormal();
        panel.raise();
        panel.requestActivate();
    }
    function dismissMacroPickers() {
        for (const picker of [launchList, designs, mixer])
            if (picker.showing) picker.item.close();
    }
    function dirtyDraft() {
        for (const tool of [scriptWindow, launchList, macros, sampler, animator])
            if (tool.showing && tool.item.dirty) return tool.item;
        return null;
    }
    function reviewDraft(action) {
        const draft = dirtyDraft();
        if (!draft) return false;
        if (draft === launchList.item) draft.cancel(action);
        else {
            if (draft === macros.item) dismissMacroPickers();
            draft.ask(action);
        }
        return true;
    }
    function finishDraft(action) {
        if (action === "close") win.close();
        if (action === "quit" && !reviewDraft(action)) {
            if (host.saving) waitForSave("quit");
            else host.finishEditor(true, false);
        }
    }
    property string pendingExit: ""
    function waitForSave(action) {
        pendingExit = action;
        saving.open();
    }
    function resumeExit() {
        if (host.saving || !pendingExit) return;
        const action = pendingExit;
        pendingExit = "";
        // A separate tool may have acquired a draft during the write.
        if (action === "quit") requestQuit();
        else win.close();
    }
    function discardForExit() {
        if (!pendingExit || !host.canDiscard) return;
        if (dirtyDraft()) {
            const action = pendingExit;
            saving.stay();
            reviewDraft(action);
            return;
        }
        host.finishEditor(pendingExit === "quit", true);
    }
    // The profile store can finish even if the independent catalog write
    // failed. Wait for the catalog result before starting the normal exit path.
    property string afterLibraryWrite: ""
    function deferLibraryExit(action) {
        if (!library.showing || !library.item.writing) return false;
        if (!afterLibraryWrite || action === "quit" ||
            (action === "close" && afterLibraryWrite === "library"))
            afterLibraryWrite = action;
        return true;
    }
    function finishLibraryWrite(failed) {
        const action = afterLibraryWrite;
        afterLibraryWrite = "";
        if (failed) {
            pendingExit = "";
            return;
        }
        if (action === "quit") requestQuit();
        else if (action === "close") win.close();
        else if (action === "library") library.item.close();
    }
    function present(action: string): QtObject {
        if (action === "recover") {
            // Do not cancel an in-flight close, refresh a review or navigate
            // behind a draft. Only an interrupted editor can accept this.
            if (!host.serviceStopped || !visible || afterLibraryWrite ||
                (pendingExit && !host.saveFailed)) return null;
            if (saving.visible) return win;
            const draft = dirtyDraft();
            if (draft) return draft === launchList.item ? actionWindow : draft;
            if (library.showing && library.item.failed) return library.item;
            return win;
        }
        // An activation supersedes Close, including a close already queued
        // by onPersisted. A failed save still needs an explicit decision.
        if (afterLibraryWrite !== "quit") afterLibraryWrite = "";
        if (pendingExit === "close") {
            pendingExit = "";
            if (!host.saveFailed) saving.close();
        }
        if (saving.visible) return win;
        // The caller spends the activation grant on the chosen window.
        if (action === "settings") return prefs.get();
        if (action === "profiles") {
            // Replace a browsing selector, never a form or confirmation.
            // Reopening the same picker would clear its search and draft.
            if (deviceList.showing && !deviceList.panel.naming) deviceList.panel.close();
            if (route.showing && !route.item.replacing) route.item.close();
            if (summary.showing) summary.item.close();
            openProfiles();
        }
        return win;
    }
    function requestQuit() {
        pendingExit = "";
        if (deferLibraryExit("quit")) return;
        if (library.showing) {
            library.item.close();
            if (library.showing) return;
            win.requestActivate();
        }
        if (prefs.showing) {
            prefs.item.close();
            win.requestActivate();
        }
        finishDraft("quit");
    }
    onClosing: event => {
        if (pendingExit === "quit" || deferLibraryExit("close") || reviewDraft("close"))
            event.accepted = false;
        else if (host.saving) {
            event.accepted = false;
            waitForSave("close");
        } else {
            for (const panel of childWindows)
                if (panel.showing) panel.item.close();
        }
    }
    Connections {
        target: win.host
        function onServiceStoppedChanged() { if (win.host.serviceStopped) win.close(); }
        function onLoginSaveFailed() {
            win.pendingExit = "";
            if (!win.host.serviceStopped) {
                win.openSettings();
                prefs.item.page = 0;
            }
        }
        function onStorageReady() {
            s.unit = win.host.lastUnit();
            s.reloadProfile(win.host.initial);
        }
        function onPersisted() {
            saving.close();
            if (win.pendingExit) Qt.callLater(win.resumeExit);
        }
    }
    FloatingPanel {
        id: saving
        readonly property bool failed: win.host.saveFailed
        // Retry can publish a new close preference. Discard uses the one
        // already in effect. Explicit Quit always stops the service.
        function destination(keep) {
            if (win.pendingExit === "quit") return "explicitQuit";
            return win.pendingExit === "close" ? s.closeAction(keep) : "";
        }
        readonly property string discardAction: destination(s.keepOnClose)
        readonly property string retryAction: destination(s.closeUnsaved ? win.host.closeToTray : s.keepOnClose)
        function describe(action) {
            if (action === "tray") return "close to tray";
            return action === "editor" ? "close the editor" : "quit Crosspoint";
        }
        onFailedChanged: {
            // Signal once per failed attempt. Other storage notifications
            // must not reopen a decision the person just dismissed.
            const inlineRecovery = mixer.showing || designs.showing || (animator.showing && animator.item.inlineSaveRecovery);
            if (failed && (win.pendingExit || !inlineRecovery)) open();
        }
        function stay() {
            win.pendingExit = "";
            close();
        }
        onOpened: keep.forceActiveFocus(Qt.PopupFocusReason)
        anchorX: (win.width - width) / 2
        width: 484; height: 152
        closePolicy: Popup.NoAutoClose
        contentItem: Column {
            spacing: 14
            Keys.onEscapePressed: saving.stay()
            Ink {
                objectName: "saveMessage"
                width: parent.width; height: 60; wrapMode: Text.WordWrap
                text: saving.failed ? "Changes could not be saved. Check the configuration folder or changes made outside Crosspoint."
                    : "Saving changes…"
            }
            Row {
                spacing: 9
                Cap {
                    id: keep
                    objectName: "keepEditing"
                    width: 130; height: 36; text: win.pendingExit ? "Keep open" : "Keep editing"
                    hint: saving.failed ? "Keep unsaved changes in this window and retry later." : "Continue editing while changes are saved."
                    onClicked: saving.stay()
                }
                Cap {
                    objectName: "retryPendingSave"
                    width: 110; height: 36; text: "Retry"
                    visible: saving.failed
                    hint: win.pendingExit ? "Retry saving, then " + saving.describe(saving.retryAction) + "." : "Retry saving your changes."
                    property string armed: ""
                    onPressed: armed = saving.retryAction
                    onCanceled: armed = ""
                    onClicked: if (armed === saving.retryAction) win.host.retrySave()
                }
                Cap {
                    objectName: "discardPendingSave"
                    width: 180; height: 36; orange: true
                    text: win.pendingExit === "quit" ? "Discard and quit" : "Discard and close"
                    visible: saving.failed && !!win.pendingExit
                    enabled: win.host.canDiscard
                    hint: enabled ? "Discard unsaved changes and " + saving.describe(saving.discardAction) + "." : "Wait for the other save to finish."
                    property string armed: ""
                    onPressed: armed = saving.discardAction
                    onCanceled: armed = ""
                    onClicked: if (armed === saving.discardAction) win.discardForExit()
                }
            }
        }
    }
    PopupLoader {
        id: guide
        sourceComponent: GuideWindow {
            readonly property bool switchesSettings: topic === "settings" || topic === "alerts" || topic === "gameAccess" || topic === "receivers"
            editor: win
            session: s
            blocked: win.popup ? "Finish the open dialog in the editor first." :
                     win.host.loading || instrument.status !== Loader.Ready ? "Waiting for the editor…" :
                     switchesSettings && prefs.showing && prefs.item.recording ? "Stop recording in Diagnostics before switching settings." :
                     s.selectedDevice.page === 2 && (win.microphone.recording || win.microphone.playing || win.microphone.duration > 0)
                        ? "Return to Mic and finish your test before leaving the page." : ""
            onVisit: topic => {
                if (blocked)
                    return;
                if (switchesSettings || topic === "diagnostics") {
                    win.openSettings();
                    prefs.item.page = prefs.item.guideTopics.indexOf(topic);
                    return;
                }
                if (win.visibility === Window.Minimized)
                    win.showNormal();
                win.raise();
                win.requestActivate();
                switch (topic) {
                case "devices": deviceList.openPicker(); break;
                case "profiles": win.openProfiles(); break;
                case "active": route.get().open(); break;
                case "keyboardDevice":
                case "mouseDevice":
                case "headsetDevice": deviceInfo.get().open(); break;
                case "assign": assignments.get().open(); break;
                case "gameMode": gameMode.open(); break;
                case "table": stages.get().open(); break;
                default:
                    gameMode.dismiss();
                    instrument.item.openSection(topic);
                    break;
                }
            }
        }
    }
    Shortcut {
        sequence: "F1"
        enabled: win.editorShortcuts
        onActivated: win.openGuide(gameMode.showing ? "gameMode" : instrument.item?.guideTopic ?? "")
    }
    PopupLoader {
        id: prefs
        sourceComponent: SettingsWindow {
            session: s
            editor: win
            host: win.host
        }
    }
    Shortcut {
        sequence: "Ctrl+,"
        enabled: win.editorShortcuts
        onActivated: win.openSettings()
    }
    Session {
        id: s
        objectName: "session"
        host: win.host
        Component.onCompleted: if (win.startPage >= 0)
            selectDevice(win.startPage)
    }
    Shell {
        anchors.fill: parent
        radius: placement.framed ? 17 : 0
    }
    Item {
        id: deck
        anchors.fill: parent
        Fascia {
            id: header
            width: parent.width
            session: s
            onDevices: deviceList.openPicker()
            onProfiles: win.openProfiles()
            onRouting: route.get().open()
            onSettings: win.openSettings()
            onGuide: win.openGuide()
            onMinimize: placement.minimize()
            onMaximize: placement.toggleMaximized()
        }
        Item {
            id: workspace
            objectName: "workspace"
            readonly property int gutter: win.sideDock ? Math.min(420, Math.max(300, Math.round(width * .205))) + 20 : 0
            readonly property int available: win.docked && !win.sideDock
                ? Math.min(height - 372, Math.round(width * .61)) : height
            width: Math.min(parent.width - 68, Math.max(1540, Math.round(height * 2.35)), 2240)
            height: parent.height - 154
            anchors.horizontalCenter: parent.horizontalCenter
            y: 96
            Item {
                id: dock
                visible: win.docked
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                width: win.sideDock ? workspace.gutter - 20 : workspace.width
                height: win.sideDock ? workspace.height : Math.max(0, workspace.height - workspace.available - 16)
            }
        }
        // One inspector follows the layout. Its active section, drill-down
        // and list position belong to the edit, regardless of the window size.
        Loader {
            id: inspector
            parent: win.docked || !summary.item ? dock : summary.item.contentItem
            anchors.fill: parent
            property bool retained: false
            // The loader is a focus scope. A child key may hold focus when
            // the dock disappears before the window has finished resizing.
            property bool dockFocus: false
            onActiveFocusChanged: if (win.docked) dockFocus = activeFocus
            active: win.docked || summary.active || retained
            visible: win.docked || summary.showing
            onLoaded: retained = true
            function focusSection() {
                if (visible && item) item.focusSection();
            }
            sourceComponent: ProfilePanel {
                session: s
                onScripts: {
                    if (summary.showing) summary.item.close();
                    scriptWindow.get().start();
                }
            }
        }
        Loader {
            id: instrument
            objectName: "instrument"
            // A live inventory update can bring in a whole keyboard. Spread
            // construction over frames and expose its controls together.
            asynchronous: !win.host.demo
            visible: status === Loader.Ready && !gameMode.showing
            x: workspace.x
            y: workspace.y + Math.round((workspace.available - height) / 2)
            width: workspace.width - workspace.gutter
            height: Math.min(workspace.available, Math.round(width * .70))
            // The specialized instruments expect all their panels. A partial
            // provider can still expose individual fields in Profile settings.
            readonly property var editors: [
                { instrument: "keyboard", view: keyboard, panels: ["lighting", "gameMode", "assignments"] },
                { instrument: "mouse", view: mouse, panels: ["sensitivity", "rate", "buttons"] },
                { instrument: "headset", view: ears, panels: ["surround", "eq", "voice"] }
            ]
            readonly property Component editor: {
                const entry = editors.find(candidate => candidate.instrument === s.selectedDevice.instrument);
                return entry && entry.panels.every(id => s.panels.some(p => p.id === id))
                    ? entry.view : null;
            }
            sourceComponent: s.selectedDevice.online && editor ? editor : offline
            onStatusChanged: {
                if (status === Loader.Loading) win.loadingDelay.start(150);
                else win.loadingDelay.stop();
            }
            readonly property string mixerKey: win.visible && win.visibility !== Window.Minimized && visible
                && s.selectedDevice.page === 2 && s.selectedDevice.online
                && (item?.page === Headphones.Mixer || item?.page === Headphones.Mic)
                ? s.selectedDevice.uid + "/" + (s.selectedDevice.instance ?? "") + "/" + (s.selectedDevice.usbPath ?? "") : ""
            onMixerKeyChanged: win.host.watchMixer(mixerKey ? s.selectedDevice.uid : "")
        }
        Well {
            anchors.fill: instrument
            visible: instrument.status === Loader.Loading && !gameMode.showing
            Ink {
                anchors.centerIn: parent
                visible: !win.loadingDelay.active
                display: true
                text: "Loading controls…"
            }
        }
        Loader {
            id: gameMode
            active: false
            anchors.fill: instrument
            readonly property bool showing: active && !!item
            readonly property bool presented: showing && win.visible && win.visibility !== Window.Minimized
            property string targetUid: ""
            readonly property string watch: presented && s.selectedUid === targetUid
                && s.selectedDevice.online && s.selectedDevice.identified
                && !win.host.demo && win.host.connected && win.host.output.supportsModeWatch ? targetUid : ""
            property string watching: ""
            onWatchChanged: {
                if (watching) win.host.perform(watching, "watchGameMode", 0);
                watching = watch;
                if (watching) win.host.perform(watching, "watchGameMode", 1);
            }
            function open() {
                if (active) return;
                targetUid = s.selectedUid;
                active = true;
                item.enter();
            }
            function dismiss() {
                if (!active) return;
                if (designs.showing) designs.item.close();
                active = false;
                instrument.item?.focusGameMode?.();
            }
            Connections {
                target: s
                function onSelectedUidChanged() { gameMode.dismiss(); }
                function onCurrentChanged() { gameMode.dismiss(); }
            }
            Shortcut {
                sequence: "Escape"
                enabled: gameMode.showing && win.editorShortcuts
                onActivated: gameMode.item.back()
            }
            sourceComponent: GameMode {
                session: s
                presented: gameMode.presented && !win.popup
                onDone: gameMode.dismiss()
                onPresets: designs.get().open()
            }
        }
        OutputStrip {
            id: strip
            s: win.editSession
            microphone: win.microphone
            docked: win.docked
            capable: !!instrument.editor
            microphonePage: instrument.item?.page === Headphones.Mic
            x: workspace.x + 12
            y: workspace.y + workspace.height + 6
            width: workspace.width - 24
            onVoiceRequested: requester => win.confirmDevice("voice", requester)
            onInspectRequested: deviceInfo.get().open()
            onReviewRequested: summary.get().open()
        }
    }
    Component {
        id: keyboard
        Keyboard {
            session: s
            previewCovered: gameMode.showing || cs.showing
            selectionEnabled: win.active && win.editorShortcuts
            onDesigns: designs.get().open()
            onAnimate: animator.get().open()
            onSampler: sampler.get().open()
            onGameMode: gameMode.open()
            onFunctionRow: source => fnRow.get().inspect(source)
            onAssignments: assignments.get().open()
            onGameLighting: cs.get().open()
            onSyncLights: syncPicker.get().open()
            onBrowseCommands: commandWindow.get().openCatalog()
            onEnableVisualizer: win.confirmDevice("visualizer")
            onMix: (field, color) => mixer.get().edit(field, color)
        }
    }
    Component {
        id: mouse
        Pointer {
            session: s
            onActions: key => assignments.get().selectMouse(key)
            onEnableMouse: requester => win.confirmDevice("mouse", requester)
            onDpiSets: designs.get().open()
            onEditStages: stages.get().open()
            onTestDpi: tester.get().open()
        }
    }
    Component {
        id: ears
        Headphones {
            session: s
            audio: win.audition
            microphone: win.microphone
            onCurves: designs.get().open()
            onVoices: effects => designs.get().openVoice(effects)
        }
    }
    Component {
        id: offline
        Well {
            objectName: "offline"
            id: disconnected
            readonly property string guideTopic: "devices"
            Column {
                anchors.centerIn: parent
                spacing: 14
                Ink {
                    width: Math.min(implicitWidth, disconnected.width - 52)
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 16
                    text: s.roster.length ? s.selectedDevice.name + "   /   " + s.connectionLabel(s.selectedDevice) : "No supported devices detected"
                    display: true
                    font.pixelSize: 21
                }
                Ink {
                    objectName: "offlineHelp"
                    width: Math.min(implicitWidth, disconnected.width - 52)
                    wrapMode: Text.WordWrap
                    readonly property string access: s.rememberedAccess(s.selectedDevice)
                    text: s.selectedDevice.presence === "identifying" ? "Checking which device is connected…"
                        : s.selectedDevice.provisional ? "Wake the device and choose Refresh to check its identity."
                        : s.selectedDevice.online && s.deviceFields.length ? (win.docked
                            ? "Review supported settings under This device." : "Open Profile settings to review the supported features.")
                        : s.selectedDevice.online ? "This device is connected. No editor is available for it."
                        : strip.waitingForMouse ? "Reconnect this mouse to resume live control."
                        : strip.headset && strip.live ? "Reconnect the receiver or stop the 7.1 output."
                        : access ? "Saved access · " + access
                        : s.selectedDevice.rememberedOnly ? "This device is offline. No saved access."
                        : s.selectedDevice.presence === "offline" ? "Wake the device or reconnect it, then check again."
                        : "Connect or wake a supported device, then refresh."
                }
                Row {
                    spacing: 8
                    Cap {
                        objectName: "refreshDevices"
                        text: "Refresh"
                        hint: "Check for reconnected devices."
                        onClicked: win.host.refresh()
                    }
                    Cap {
                        id: switchDevice
                        objectName: "offlineDevices"
                        visible: s.roster.length > 0
                        text: "Devices"
                        hint: "Choose another device · Ctrl+D"
                        onClicked: deviceList.openPicker(switchDevice)
                    }
                    OutputKey {
                        objectName: "offlineAudio"
                        destination: s.selectedUid
                        visible: !!s.selectedDevice.savedAccess?.visualizer
                        enabled: !s.permissionBlock
                        width: 128
                        text: "Revoke audio"
                        hint: s.permissionBlock || "Stop using desktop audio for this keyboard’s lighting. Keep its other permissions."
                        onTriggered: win.host.keyboardMode(destination, "stopVisualizer")
                    }
                    Cap {
                        visible: !!s.selectedDevice.savedAccess?.gameMode
                        objectName: "offlineMode"
                        text: "Game Mode"
                        hint: "Edit blocks or stop syncing this offline keyboard."
                        onClicked: gameMode.open()
                    }
                    OutputKey {
                        objectName: "offlineAssignments"
                        destination: s.selectedUid
                        visible: !!s.selectedDevice.savedAccess?.assignments
                        enabled: !s.permissionBlock
                        width: 156
                        text: "Stop assignments"
                        hint: s.permissionBlock || "Forget assignment access for this keyboard. Your mappings stay in the profile."
                        onTriggered: win.host.keyboardMode(destination, "stopAssignments")
                    }
                }
            }
        }
    }
    PopupLoader {
        id: tester
        sourceComponent: DpiTest {
            session: s
            suspended: stages.showing
            anchorX: (win.width - width) / 2
            y: (win.height - height) / 2
            onEditStages: stages.get().open()
        }
    }
    PopupLoader {
        id: deviceInfo
        sourceComponent: DeviceStatus {
            onEditSlot: (number, table) => stages.get().openSlot(number, table)
            session: s
            anchorX: (win.width - width) / 2
            y: (win.height - height) / 2
        }
    }
    PopupLoader {
        id: stages
        sourceComponent: DpiTable {
            session: s
            anchorX: (win.width - width) / 2
            y: (win.height - height) / 2
        }
    }
    PopupLoader {
        id: sampler
        sourceComponent: SamplerEditor {
            editor: win
            origin: s
            onFinish: action => win.finishDraft(action)
        }
    }
    PopupLoader {
        id: animator
        sourceComponent: AnimationEditor {
            editor: win
            origin: s
            onFinish: action => win.finishDraft(action)
        }
    }
    PopupLoader {
        id: designs
        sourceComponent: Presets {
            macroEditor: macros.showing ? macros.item : null
            blockEditor: gameMode.showing && !macros.showing ? gameMode.item : null
            onClosed: if (gameMode.showing && blocking) gameMode.item.focusPresets()
            parent: win.actionWindow.contentItem
            session: s
            anchorX: (win.actionWindow.width - width) / 2
            y: (win.actionWindow.height - height) / 2
        }
    }
    PopupLoader {
        id: assignments
        sourceComponent: Assignments {
            session: s
            presented: win.visible && win.visibility !== Window.Minimized
            anchorX: (win.width - width) / 2
            y: (win.height - height) / 2
            fnKnown: fnRow.reading > 0
            onInvert: source => fnRow.get().inspect(source)
            onEditMacro: macros.get().start()
            onOpenLibrary: macroList.get().start()
            onOpenShortcuts: launchList.get().start()
        }
    }
    PopupLoader {
        id: launchList
        sourceComponent: LaunchShortcuts {
            // Discarding the shortcut draft must still leave the outer
            // macro a chance to veto a close or a tray quit.
            onFinish: action => {
                if (action === "macro") macros.item.ask("cancel");
                else if (!win.reviewDraft(action)) win.finishDraft(action);
            }
            onClosed: {
                if (forMacro && macros.showing)
                    macros.item.acceptLaunch(chosen, previous, changed);
            }
            origin: assignments.item
            parent: win.actionWindow.contentItem
            anchorX: (win.actionWindow.width - width) / 2
            y: (win.actionWindow.height - height) / 2
        }
    }
    PopupLoader {
        id: macroList
        sourceComponent: MacroLibrary {
            origin: assignments.item
            anchorX: (win.width - width) / 2
            y: (win.height - height) / 2
            onEdit: id => macros.get().start(id, true)
        }
    }
    PopupLoader {
        id: macros
        sourceComponent: MacroEditor {
            editor: win
            origin: assignments.item
            shortcutDraft: launchList.showing && launchList.item.dirty
            onReviewShortcut: launchList.item.cancel("macro")
            onDismissPickers: win.dismissMacroPickers()
            helpScope: win.pickerScope
            suspended: designs.showing || mixer.showing || launchList.showing
            onChooseLaunch: previous => launchList.get().start(previous)
            onSavedShared: id => { if (macroList.showing) macroList.item.reload(id); }
            onMix: color => mixer.get().edit("macroColor", color)
            onLibrary: designs.get().open()
            onFinish: action => win.finishDraft(action)
        }
    }
    PopupLoader {
        id: fnRow
        // The nested task and the assignment selector share one observation.
        // Returning to the selected slot must not cancel its pending readback.
        readonly property string watch: (showing || assignments.showing) && win.visible && win.visibility !== Window.Minimized
            && !!s.selectedDevice.assignmentReady
            && !win.host.demo && win.host.connected && win.host.output.supportsFnWatch ? s.selectedUid : ""
        property string watching: ""
        property int retired: 0
        readonly property int reading: watch && win.host.output.unlocked && !win.host.output[watch + "/fnBusy"]
            && win.host.output[watch + "/fnRevision"] !== retired ? win.host.output[watch + "/fnRevision"] || 0 : 0
        onWatchChanged: {
            if (watching) win.host.perform(watching, "watchFn", 0);
            watching = watch;
            if (watching) {
                retired = win.host.output[watching + "/fnRevision"] || 0;
                win.host.perform(watching, "watchFn", 1);
            }
        }
        sourceComponent: FunctionRow {
            session: s
            reading: fnRow.reading
            onRequested: (action, revision) => {
                fnRow.retired = fnRow.reading;
                win.host.perform(s.selectedUid, action, revision);
            }
            anchorX: (win.width - width) / 2
            y: (win.height - height) / 2
        }
    }
    PopupLoader {
        id: syncPicker
        sourceComponent: LightingSync {
            session: s
            anchorX: (win.width - width) / 2
            y: (win.height - height) / 2
        }
    }
    PopupLoader {
        id: cs
        sourceComponent: GameLighting {
            onManageAccess: {
                if (prefs.showing && prefs.item.recording) {
                    issue = "Stop recording in Diagnostics before switching settings.";
                    return;
                }
                close();
                win.openSettings();
                prefs.item.page = prefs.item.guideTopics.indexOf("gameAccess");
            }
            session: s
            anchorX: (win.width - width) / 2
            y: (win.height - height) / 2
            onMix: (field, color) => mixer.get().edit(field, color)
        }
    }
    PopupLoader {
        id: mixer
        sourceComponent: ColorMixer {
            onMacroColor: color => macros.item.badge(color)
            parent: win.actionWindow.contentItem
            session: s
            anchorX: (win.actionWindow.width - width) / 2
            y: (win.actionWindow.height - height) / 2
        }
    }
    function confirmDevice(mode, requester = null) {
        const panel = consent.get();
        if (panel.visible) return;
        panel.unit = s.selectedDevice.uid;
        panel.instance = s.selectedDevice.instance ?? "";
        panel.profile = win.host.active;
        panel.target = s.profile.title;
        panel.mode = mode;
        panel.requester = requester;
        if (panel.targeted) {
            panel.review = panel.requestTarget;
            if (!panel.review) return;
            if (panel.mouse) panel.revision = instrument.item.softwareRevision;
            panel.deviceLabel = s.unitName(panel.unit, true);
        }
        panel.open();
    }
    PopupLoader {
        id: consent
        sourceComponent: FloatingPanel {
            id: permission
            property string unit
            property string instance
            property string profile
            property string target
            property string mode
            readonly property bool mouse: mode === "mouse"
            property Cap requester
            property string deviceLabel
            property string review
            property int revision
            readonly property bool targeted: permission.mouse || permission.input
            readonly property string requestTarget: {
                if (!targeted || !sameTarget || !requester?.visible || !win.visible || win.visibility === Window.Minimized)
                    return "";
                if (permission.mouse)
                    return win.active && instrument.item?.softwareTarget ? instrument.item.softwareTarget() : "";
                return strip.micPage && win.host.connected && win.host.output.unlocked && s.currentOutput
                    && !strip.receiverOnly && !strip.device.unconfirmed && !strip.outputReport.voiceOwner ? unit : "";
            }
            // Once withdrawn, a request must not revive when the game exits,
            // the cable is plugged back in or Plasma unlocks again.
            onRequestTargetChanged: if (targeted && visible && requestTarget !== review) review = ""
            Connections {
                target: win.host
                enabled: permission.input && permission.visible
                function onHeadsetConnectionChanged(unit) {
                    if (unit === permission.unit) permission.review = "";
                }
            }
            onOpened: {
                if (permission.mouse)
                    win.host.perform(unit, "reviewMouse", 1);
                if (targeted)
                    cancelConsent.forceActiveFocus(Qt.TabFocusReason);
            }
            onClosed: {
                if (permission.mouse)
                    win.host.perform(unit, "reviewMouse", 0);
                if (targeted) {
                    if (requester?.enabled && requester.visible && sameTarget)
                        requester.restoreFocus();
                    requester = null;
                    review = "";
                }
            }
            readonly property bool sameTarget: unit === s.selectedDevice.uid
                && instance === (s.selectedDevice.instance ?? "") && profile === win.host.active && target === s.profile.title
            readonly property string block: targeted && (!review || review !== requestTarget)
                ? "This request expired. Cancel and reopen it to review the current settings."
                : permission.mouse ? (!win.host.output.unlocked ? "Waiting for Plasma to confirm the screen is unlocked." : "")
                : !permission.sameTarget ? "The device or profile changed. Reopen this request."
                : permission.input ? strip.voiceBlock
                : !permission.audio || s.pattern !== "audio" ? "Select the audio visualizer first."
                : s.lightingBlock
            readonly property bool audio: mode === "visualizer"
            readonly property bool input: mode === "voice"
            width: 428
            height: notice.implicitHeight + 38
            anchorX: (win.width - width) / 2
            // Leave the entire press target clear of both choices at minimum height.
            y: permission.mouse && requester ? Math.max(14, Math.min((win.height - height) / 2,
                    requester.mapToItem(win.contentItem, 0, 0).y - height - 16)) : (win.height - height) / 2
            contentItem: Column {
                id: notice
                spacing: 12
                Ink {
                    text: permission.input ? "Start voice input?" : permission.audio ? "Allow playback for lighting?" : "Use buttons and report rate?"
                    font.pixelSize: 19
                    display: true
                }
                Ink {
                    objectName: permission.input ? "voiceReviewTarget" : "mouseReviewTarget"
                    visible: permission.targeted
                    width: parent.width
                    text: permission.deviceLabel + "   /   " + permission.profile
                    color: "#ffc18c"
                    maximumLineCount: 2
                    wrapMode: Text.Wrap
                }
                Ink {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: permission.input ? "Choose Crosspoint Voice in your game or call. Voice settings follow the active profile."
                        : permission.audio ? "The lights will react to sound on the default desktop output, including calls. Crosspoint processes it locally and never saves or sends audio."
                        : "Buttons and rate follow the active profile and panel locks. Shortcuts send keys and clicks to the focused app while Plasma is unlocked."
                }
                Ink {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: permission.input ? "Closing the editor keeps voice input running. Stop, lock, suspend or quit to end it."
                        : permission.audio ? "Access applies to this keyboard across profiles. It pauses on screen lock or when no bars can show. Use Revoke audio in Effects to stop."
                        : "Stop restores buttons and rate. Quit also restores DPI. Newer hardware changes take precedence."
                }
                Ink {
                    objectName: permission.input ? "voiceReviewStatus" : "mouseReviewStatus"
                    visible: permission.targeted
                    width: parent.width
                    height: 39
                    wrapMode: Text.WordWrap
                    color: permission.block ? "#ffc18c" : "#c2cbce"
                    text: permission.block || (permission.input ? "Apps may switch to another microphone when voice input stops."
                        : "Left and right click stay available. Pass through uses the software mapping.")
                }
                Row {
                    spacing: 10
                    Cap {
                        id: cancelConsent
                        objectName: "cancelConsent"
                        showHint: false
                        text: "Cancel"
                        width: 120
                        onClicked: permission.close()
                    }
                    Cap {
                        objectName: permission.input ? "consentVoice" : permission.audio ? "consentAudio" : "consentMouse"
                        width: 264
                        ivory: enabled
                        enabled: !permission.block
                        showHint: !permission.targeted && !!permission.block
                        hint: permission.block || text
                        text: permission.input ? "Start voice input" : permission.mouse ? "Allow for this session" : "Enable and remember"
                        onClicked: {
                            if (permission.block) return;
                            if (permission.input)
                                win.host.perform(permission.unit, "voice", 1);
                            else if (permission.mouse)
                                win.host.perform(permission.unit, "allowMouse", permission.revision);
                            else if (win.host.requestProfileOutput(s.current, permission.unit, "lighting"))
                                win.host.keyboardMode(permission.unit, permission.mode);
                            permission.close();
                        }
                    }
                }
            }
        }
    }
    PopupLoader {
        id: scriptWindow
        sourceComponent: ScriptWindow {
            editor: win
            session: s
            onFinish: action => win.finishDraft(action)
        }
    }
    PopupLoader {
        id: summary
        sourceComponent: FloatingPanel {
            width: 383
            height: Math.min(675, parent.height - 116)
            anchorX: win.width - width - 34
            padding: 8
            contentItem: Item {}
            onOpened: inspector.focusSection()
        }
    }
    PopupLoader {
        id: deviceList
        readonly property Picker panel: item as Picker
        property Item opener
        property string originalUnit
        function openPicker(from = header.deviceKey) {
            opener = from === win.contentItem ? header.deviceKey : from;
            originalUnit = s.selectedUid;
            (get() as Picker).open();
        }
        onShowingChanged: {
            if (showing || !win.visible) return;
            // The originating panel may have been replaced while the picker was open.
            const key = originalUnit === s.selectedUid && opener?.visible && opener.enabled
                ? opener : header.deviceKey;
            opener = null;
            const cap = key as Cap;
            if (cap) cap.restoreFocus();
            else key.forceActiveFocus(Qt.BacktabFocusReason);
        }
        sourceComponent: Picker {
            session: s
            devices: true
            anchorX: header.deviceX
        }
    }
    PopupLoader {
        id: games
        sourceComponent: Picker {
            session: s
            anchorX: header.profileX
            onShowLibrary: add => win.openLibrary(add)
        }
    }
    PopupLoader {
        id: commandWindow
        sourceComponent: CommandBrowser {
            editor: win
            session: s
            onReturnToCommands: applied => {
                win.requestActivate();
                if (applied)
                    instrument.item?.refreshCommands?.();
            }
        }
    }
    PopupLoader {
        id: library
        sourceComponent: ToolWindow {
            id: browser
            objectName: "libraryWindow"
            editor: win
            caption: choosing ? "Choose a profile match" : "Games and applications"
            role: win.host.demo ? "" : "installed"
            minimumWidth: 960
            minimumHeight: 600
            opening: Qt.size(1160, 720)
            property var picked: null
            readonly property alias writing: page.writing
            readonly property bool failed: page.catalog?.failed ?? false
            function focusSearch() { page.focusSearch(); }
            onClosing: event => {
                if (win.deferLibraryExit("library")) {
                    event.accepted = false;
                    return;
                }
                page.cancel();
                if (choosing) {
                    win.requestActivate();
                    games.item.returnToGame(picked);
                }
                picked = null;
            }
            Shortcut {
                sequence: "Escape"
                onActivated: page.editing ? page.cancel() : browser.close()
            }
            Shortcut { sequences: [StandardKey.Find]; onActivated: page.focusSearch() }
            GameLibrary {
                id: page
                parent: browser.workArea
                anchors.fill: parent
                session: s
                adding: browser.choosing
                blocked: !adding && win.popup
                onWritingChanged: if (!writing) win.finishLibraryWrite(catalog.failed)
                onBack: {
                    const choose = browser.choosing;
                    browser.close();
                    if (!choose && !browser.visible) {
                        win.requestActivate();
                        win.openProfiles();
                    }
                }
                onPicked: game => {
                    const choose = browser.choosing;
                    browser.picked = game;
                    browser.close();
                    if (!choose && !browser.visible) {
                        win.requestActivate();
                        games.get().chooseInstalled(game);
                    }
                }
            }
        }
    }
    Shortcut {
        sequence: "Ctrl+L"
        enabled: win.editorShortcuts
        onActivated: win.openLibrary()
    }
    PopupLoader {
        id: route
        sourceComponent: Routing {
            session: s
            anchorX: header.activeX
            onQuitRequested: win.requestQuit()
        }
    }
    Shortcut {
        sequence: "Ctrl+D"
        enabled: win.editorShortcuts
        onActivated: deviceList.openPicker(win.activeFocusItem)
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: win.editorShortcuts && win.active
        onActivated: {
            if (instrument.visible && instrument.item?.editingCommands)
                instrument.item.searchCommands();
            else
                win.openProfiles();
        }
    }
    Shortcut {
        sequence: "Ctrl+PgDown"
        enabled: win.editorShortcuts
        onActivated: s.step(1)
    }
    Shortcut {
        sequence: "Ctrl+PgUp"
        enabled: win.editorShortcuts
        onActivated: s.step(-1)
    }
    Shortcut {
        sequences: [StandardKey.Undo]
        enabled: win.editorShortcuts
        onActivated: s.undo()
    }
    Shortcut {
        sequences: [StandardKey.Close]
        enabled: !win.toolActive
        onActivated: win.close()
    }
    Shortcut {
        // Every window shares the same draft review before exiting.
        sequence: "Ctrl+Q"
        context: Qt.ApplicationShortcut
        enabled: win.active || win.toolActive
        onActivated: win.requestQuit()
    }
    Shortcut {
        sequence: "F11"
        enabled: !win.toolActive
        onActivated: placement.toggleFullscreen()
    }
    WindowEdges { target: win; framed: placement.framed }
}

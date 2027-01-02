pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: strip
    required property Session s
    required property var microphone
    required property bool docked
    required property bool capable
    required property bool microphonePage
    signal voiceRequested(Item requester)
    signal inspectRequested()
    signal reviewRequested()
    function focusReview() {
        if (review.visible) review.forceActiveFocus(Qt.TabFocusReason);
    }
    readonly property var host: s.host
    height: 40
    readonly property var device: s.selectedDevice
    readonly property var outputReport: strip.host.output
    readonly property bool offlineKeyboard: device.page === 0 && !device.online
    readonly property bool live: !offlineKeyboard && !!outputReport[device.uid + "/enabled"]
    readonly property bool waitingForMouse: device.page === 1 && !!outputReport[device.uid + "/waitingForMouse"]
    readonly property bool busy: !offlineKeyboard && !!outputReport[device.uid + "/busy"]
    readonly property bool headset: device.page === 2
    readonly property bool receiverOnly: headset && device.presence === "receiverOnly"
    readonly property string receiverWarning: !headset ? ""
        : strip.host.headsetIssues[device.uid + "/noise"] && !strip.host.headsetInfo.applying ? "Noise reduction unconfirmed · Check Device"
        : strip.host.headsetIssues[device.uid + "/power"] ? "Power-off delay unconfirmed · Check Power"
        : strip.host.headsetIssues[device.uid + "/sidetone"] ? "Sidetone unconfirmed · Check Mixer" : ""
    readonly property bool micPage: headset && device.online && microphonePage
    readonly property bool ownVoice: !!outputReport.voiceOwner && outputReport.voiceOwner === device.uid
    readonly property string voiceStatus: outputReport[device.uid + "/voiceStatus"] ?? ""
    readonly property bool voiceError: !!outputReport[device.uid + "/voiceError"]
    readonly property string voiceBlock: !micPage ? "Open Microphone on this headset."
        : !host.connected ? "Reconnect to the tray first."
        : !outputReport.supportsVoice ? "Quit and reopen Crosspoint to use live voice input."
        : outputReport.voiceOwner ? "Stop voice input on " + s.unitName(outputReport.voiceOwner) + " before switching."
        : receiverOnly ? "Turn on the headset in LIGHTSPEED mode before starting voice input."
        : device.unconfirmed ? "Confirm this headset’s identity first."
        : !s.saved || host.saveFailed ? "Save changes before starting voice input."
        : !activeEdit ? activationHint
        : microphone.recording || microphone.playing ? "Stop the test to start voice input."
        : !outputReport.unlocked ? "Unlock Plasma to start voice input."
        : !s.currentOutput ? s.outputWait
        : host.adjusting ? "Checking microphone levels…"
        : !("source" in s.mixerLevels) ? s.inputIssue || "Microphone unavailable · Refresh the input"
        : s.mixerLevels.sourceMute ? "Microphone muted"
        : !(s.mixerLevels.source > 0) ? "Mic gain at zero" : ""
    readonly property string activationHint: "Edit " + host.active + " to keep the current route, or pin "
        + s.profile.title + " to activate it."
    readonly property bool activeEdit: s.activeEdit
    readonly property bool remembered: device.online && !!outputReport[device.uid + "/saved"]
    readonly property string access: device.online ? (s.outputRequest.saved ?? "")
        : device.savedDpi ? "dpi" : device.savedAccess?.typing ? "typing" : device.savedAccess?.lighting ? "lighting" : ""
    readonly property string requested: device.online ? (s.outputRequest.active ?? "") : ""
    readonly property bool release: live || remembered || waitingForMouse || !!requested || (!!access && !device.online)
    readonly property bool dormant: !!access && !release
    readonly property bool dpiRetry: requested === "dpi" && !live && (!!outputReport[device.uid + "/error"] || waitingForMouse)
    readonly property bool keyboardRetry: s.typingInterrupted ||
        ((requested === "lighting" || requested === "typing") && remembered && !!outputReport[device.uid + "/error"])
    readonly property string releaseHint: "Use the device’s own settings across all profiles. "
        + (device.page === 0 ? "Forget lighting, typing and audio access." : "Restore the mouse and stop automatic DPI.")
        + (s.outputRequest.profiles?.length ? "\nSaved for " + s.outputRequest.profiles.join(", ") : "")
    readonly property bool sharing: !headset && !!s.lockOwner(device.page === 0 ? "pattern" : "dpi")
    readonly property string applyBlock: !strip.host.connected ? "Reconnect to the tray first."
        : !s.saved || host.saveFailed ? "Save changes before applying."
        : !device.online ? "Reconnect the device first."
        : receiverOnly ? "Turn on the headset in LIGHTSPEED mode before starting playback."
        : device.unconfirmed || (!headset && !device.identified) ? "Confirm this device’s identity first."
        : !activeEdit && !sharing ? activationHint
        : headset && !s.currentOutput ? s.outputWait
        : ""
    readonly property string mode: device.page === 0 ? "lighting" : "DPI"
    readonly property string status: outputReport[device.uid + "/status"] ?? ""
    readonly property string actionError: outputReport[device.uid + "/actionError"] || outputReport[device.uid + "/textError"]
        || outputReport[device.uid + "/audioCycleError"] || outputReport[device.uid + "/shortcutError"] || ""
    function message() {
        if (strip.host.loading) return "Loading profiles…";
        if (strip.host.saving && !strip.host.saveFailed) return "Saving changes…";
        if (strip.host.error || !s.saved)
            return strip.host.error || "Profile was not saved";
        if (strip.host.serviceStopped) return "Tray stopped. Save your work and reopen Crosspoint.";
        if (strip.host.demo)
            return "Sample devices    /    Changes stay in this window";
        if (ownVoice && (!device.online || voiceError))
            return voiceStatus;
        if (waitingForMouse && (!device.online || s.currentOutput))
            return "Waiting for the mouse · Live DPI will resume when it reconnects";
        if (!device.online)
            return headset && live ? (outputReport[device.uid + "/error"] && status ? status : "Receiver disconnected") : "Device unavailable";
        if (receiverWarning)
            return receiverWarning;
        if (receiverOnly)
            return "Receiver only · Check LIGHTSPEED mode.";
        if (!capable)
            return s.panels.length ? "Profile settings only" : "No controls available for this device";
        if (!strip.host.connected)
            return "Live control unavailable · Restart Crosspoint";
        if (micPage && !ownVoice && voiceBlock)
            return voiceBlock;
        if (!s.currentOutput)
            return s.outputWait;
        if (micPage && voiceError)
            return voiceStatus;
        if (!micPage && outputReport[device.uid + "/error"])
            return strip.status;
        if (s.typingInterrupted)
            return strip.status || "Keyboard input unavailable · Retry";
        if (actionError)
            return actionError;
        if (outputReport[device.uid + "/modeError"])
            return "Game Mode paused · Open Game Mode to retry";
        if (strip.live && s.saving)
            return s.saving === "low" ? "Low battery lighting · Open Power to stop" : s.saving === "dark" ? "Idle · Lights off" : "Inactivity lighting";
        if (!activeEdit && sharing)
            return "Shared edits apply now · " + strip.host.active + " active";
        if (!activeEdit)
            return "Editing " + s.profile.title + " · " + strip.host.active + " active";
        if (micPage)
            return ownVoice ? voiceStatus : "Start voice input for games or calls.";
        if (busy)
            return "Waiting for " + device.name;
        if (device.unconfirmed)
            return "Preview only · Wake the device and refresh to confirm its identity";
        if (device.page === 0 && !device.identified)
            return "Preview only · This keyboard has no unique identity";
        if (s.pattern === "screen" && s.gameColors)
            return "Game lighting active · Share a monitor when it ends";
        if (strip.live && s.pattern === "screen" && outputReport[device.uid + "/screenStatus"])
            return outputReport[device.uid + "/screenStatus"];
        if (strip.live && outputReport[device.uid + "/audioStatus"] !== undefined)
            return outputReport[device.uid + "/audioStatus"] || outputReport.monitor || "Waiting for desktop output";
        if (headset)
            return strip.status || "Select Crosspoint 7.1 for game audio after starting the output.";
        if (dormant && s.outputRequest.profiles?.length)
            return "Hardware · Saved for " + s.outputRequest.profiles.join(", ");
        return strip.status || (requested ? "Waiting for " + host.active : "Device settings · Edit " + mode + " to apply this profile");
    }
    // Compact labels reserve space for recovery even at the minimum width
    // with a shared monitor, a live microphone and an unsaved draft.
    readonly property bool compact: width < 1110 && (voice.visible || stopScreen.visible || retrySave.visible
                                                     || releaseDormant.visible || retry.visible)
    OutputKey {
        id: output
        objectName: "liveOutput"
        destination: strip.release ? "release/" + strip.device.uid : JSON.stringify([
            strip.device.uid, strip.device.instance, strip.device.link, strip.host.active,
            strip.s.settingDestination(strip.device.page === 0 ? "pattern" : strip.headset ? "spatial" : "dpi")
        ])
        visible: !strip.host.demo && ((strip.device.online && strip.capable) || strip.release) && !strip.micPage
        enabled: strip.host.connected && (!strip.busy || (strip.headset && strip.release))
                 && (strip.release ? strip.headset || !strip.s.permissionBlock : !strip.applyBlock)
        width: visible ? (strip.compact ? 121 : 160) : 0
        height: 36
        size: 14
        latched: strip.headset && strip.live
        text: strip.busy && !latched ? "Applying…" : strip.headset ? (latched ? "Stop 7.1 output" : "Start 7.1 output")
              : strip.release ? "Use hardware" : strip.device.page === 0 ? "Apply lighting" : "Apply DPI"
        hint: !strip.host.connected ? "Reconnect to the tray first."
              : strip.release && !strip.headset && strip.s.permissionBlock ? strip.s.permissionBlock
              : strip.busy && !latched ? "Waiting for " + strip.device.name
              : !strip.release && strip.applyBlock ? strip.applyBlock
              : strip.headset ? (latched ? "Remove this virtual output. Applications using it may return to the default device." : "Create a PipeWire output for this session. Choose it in the game or Plasma’s volume mixer.")
              : strip.release ? strip.releaseHint : strip.device.page === 0
              ? "Apply the saved lighting for this profile. Typing and audio access are separate."
              : "Apply the saved DPI when this profile is active."
        onTriggered: {
            if (strip.headset)
                strip.host.perform(strip.device.uid, "playback", latched ? 0 : 1);
            else if (strip.release)
                strip.host.releaseProfileOutput(strip.device.uid);
            else
                strip.s.applyOutput(strip.device.page === 0 ? "lighting" : "dpi");
        }
    }
    OutputKey {
        id: releaseDormant
        objectName: "releaseSaved"
        destination: strip.device.uid
        visible: strip.dormant
        enabled: !strip.s.permissionBlock
        x: output.width + 6
        width: visible ? (strip.compact ? 111 : 132) : 0
        height: 36
        text: "Use hardware"
        hint: strip.s.permissionBlock || strip.releaseHint
        onTriggered: strip.host.releaseProfileOutput(strip.device.uid)
    }
    OutputKey {
        id: forgetTyping
        objectName: "forgetTyping"
        destination: strip.device.uid
        visible: strip.access === "typing"
        enabled: !strip.s.permissionBlock
        x: releaseDormant.x + (releaseDormant.visible ? releaseDormant.width + 6 : 0)
        height: 36
        width: visible ? (strip.compact ? 110 : 130) : 0
        size: 14
        text: "Forget typing"
        hint: strip.s.permissionBlock || "Stop reading key presses for typing effects across all profiles on this keyboard. Keep colors and saved effects."
        onTriggered: strip.host.keyboardMode(strip.device.uid, "stopTyping")
    }
    OutputKey {
        id: retry
        objectName: "retryOutput"
        visible: strip.device.online && strip.s.currentOutput && !strip.busy && (strip.keyboardRetry || strip.dpiRetry)
        enabled: strip.host.connected && !strip.device.unconfirmed && !!strip.device.identified
        destination: JSON.stringify([
            strip.device.uid, strip.device.instance, strip.device.link, strip.host.active, strip.requested
        ])
        x: forgetTyping.x + (forgetTyping.visible ? forgetTyping.width + 6 : 0)
        height: 36
        width: visible ? 68 : 0
        text: "Retry"
        hint: !enabled ? strip.applyBlock : strip.dpiRetry ? "Retry the active DPI on this mouse."
              : "Reconnect the saved keyboard and check input access."
        onTriggered: {
            if (strip.dpiRetry) strip.host.control(strip.device.uid, true);
            else strip.host.perform(strip.device.uid, "retryKeyboard");
        }
    }
    OutputKey {
        id: stopScreen
        objectName: "stopSampler"
        destination: strip.outputReport.screenOwner || ""
        visible: !!strip.outputReport.screenOwner
        x: retry.x + (retry.visible ? retry.width + 6 : 0)
        width: strip.compact ? 106 : 136
        height: 36
        size: 14
        latched: true
        text: "Stop sharing"
        hint: "Stop monitor sharing for the keyboard. Leave live lighting on."
        onTriggered: strip.host.perform(destination, "stopSampler")
    }
    OutputKey {
        id: voice
        objectName: "voiceInput"
        destination: latched ? "stop/" + strip.outputReport.voiceOwner
                             : JSON.stringify([strip.device.uid, strip.device.instance, strip.host.active, strip.s.profile.title])
        visible: !strip.host.demo && (strip.micPage || latched)
        enabled: latched || !strip.voiceBlock
        latched: !!strip.outputReport.voiceOwner
        x: stopScreen.x + (stopScreen.visible ? stopScreen.width + 6 : 0)
        width: strip.compact && latched ? 93 : 160
        height: 36
        size: 14
        text: latched ? (strip.compact ? "Stop mic" : "Stop voice input") : "Start voice input"
        hint: latched ? "Stop voice input on " + strip.s.unitName(strip.outputReport.voiceOwner)
            + ". Apps may switch to another input."
            : strip.voiceBlock || "Create a microphone for this session. Choose Crosspoint Voice in the game or chat app."
        onTriggered: {
            if (latched) strip.host.perform(strip.outputReport.voiceOwner, "voice", 0);
            else strip.voiceRequested(voice);
        }
    }
    Ink {
        id: readout
        objectName: "outputStatus"
        x: voice.x + (voice.visible ? voice.width + 6 : 0) + (output.visible ? 8 : 0)
        height: 36
        readonly property real space: Math.max(0, inspect.x - x - (inspect.visible ? 8 : 0))
        width: Math.max(0, space - (retrySave.visible ? retrySave.width + 8 : 0))
        visible: width > 0
        font.pixelSize: 14
        readonly property string detail: strip.message()
        FontMetrics { id: measure; font: readout.font }
        text: {
            if (!retrySave.visible || Math.ceil(measure.advanceWidth(detail)) <= width)
                return detail;
            const summary = "Unsaved changes";
            return Math.ceil(measure.advanceWidth(summary)) <= width ? summary : "Unsaved";
        }
        color: strip.host.error || !strip.s.saved || strip.receiverWarning || strip.actionError || strip.s.typingInterrupted ||
               (strip.micPage ? strip.voiceError : strip.outputReport[strip.device.uid + "/error"])
            ? "#ffb47f" : strip.s.currentOutput && (strip.micPage ? strip.ownVoice : strip.live) ? "#a0e5cf" : "#c4d0d6"
        Help { text: readout.detail }
    }
    Cap {
        id: retrySave
        objectName: "retrySave"
        visible: strip.host.saveFailed
        width: Math.min(104, readout.space)
        height: 36
        x: readout.x + readout.space - width
        orange: true
        text: "Retry save"
        size: 14
        hint: "Retry saving all pending changes. Crosspoint will keep conflicting files intact."
        onClicked: strip.host.retrySave()
    }
    Cap {
        id: inspect
        objectName: "inspectDevice"
        visible: strip.device.online && strip.capable
        width: visible ? (strip.compact ? 81 : 96) : 0
        height: 36
        anchors.right: parent.right
        anchors.rightMargin: review.visible ? review.width + 8 : 0
        text: "Device…"
        size: 14
        hint: strip.headset ? "Check firmware or adjust noise reduction on the headset microphone." :
            strip.device.page === 0 ? "Check keyboard settings, adjust hardware brightness or inspect onboard lighting." :
            "Check DPI, report rate, memory and firmware against the selected profile."
        onClicked: strip.inspectRequested()
    }
    NavigationKey {
        id: review
        objectName: "reviewChanges"
        marks: strip.s.inspectorMarks
        activityHint: marks & 1 ? "a device feature is active" : ""
        customHint: marks & 2 ? "this profile has its own settings" : ""
        visible: !strip.docked
        readonly property bool compact: strip.compact && strip.width - readout.x < inspect.width + 16 + 175 + 270
        width: compact ? 91 : 175
        height: 36
        anchors.right: parent.right
        text: compact ? "Profile…" : "Profile settings" + (strip.s.fields.length ? "   ·   " + strip.s.fields.length : "")
        size: 14
        hint: "Inspect overrides or lock settings across profiles." + (strip.s.lockSummary ? "\n" + strip.s.lockSummary : "")
        onClicked: strip.reviewRequested()
    }
}

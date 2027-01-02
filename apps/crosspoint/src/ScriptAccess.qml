pragma ComponentBehavior: Bound
import QtQuick

Well {
    id: access
    required property var host
    required property var review
    required property string profile
    required property string unit
    required property string title
    required property string deviceName
    required property int page
    required property bool linked
    required property bool bound
    required property bool saved
    required property bool busy
    signal permit(int outputs, var selection)
    property bool confirming: false
    property int choices: 0
    property var selection: []
    readonly property var selected: review.macros.filter(m => selection.includes(m.id))
    readonly property bool missing: selected.some(m => (choices & m.outputs) !== m.outputs)
    readonly property real rowWidth: scroll.width - rail.gutter - 5
    readonly property var device: host.devices.find(item => item.uid === unit)
    readonly property var outputReport: host.output
    readonly property bool service: host.connected && !!outputReport.supportsScripts && !host.demo
    readonly property bool online: !!device?.online && (host.demo || !!device?.identified)
    readonly property bool paused: service && !!outputReport[unit + "/scriptPaused"]
    readonly property bool here: service && host.active === profile && outputReport.outputProfile === profile
    // A saved link, the resident's accepted grant and a running interpreter
    // can be three different revisions during publication or a profile switch.
    readonly property bool accepted: here && linked && review.matches && !!review.revision &&
        outputReport[unit + "/scriptApproval"] === review.revision
    readonly property bool current: accepted && online && !!outputReport.unlocked && !outputReport[unit + "/scriptChecking"] &&
        outputReport[unit + "/scriptRevision"] === review.revision
    readonly property bool running: current && !paused && outputReport[unit + "/scriptRunning"] === title
    readonly property string failure: current && paused ? outputReport[unit + "/scriptError"] ?? "" : ""
    readonly property string prerequisite: page === 0 ? "Enable Fn inversion, then choose Use assignments." : "Apply DPI, then choose Use buttons and rate."
    readonly property string issue: !linked ? "Save and link a script to this profile first."
        : !bound ? "Select “" + title + "” to change its access, or save and link the current draft."
        : !saved ? "Save your changes to review the new source. The saved version is still linked."
        : !review.controls.length ? "Assign Profile script to a control in Assignments, then reopen Scripts."
        : !online ? "Reconnect this identified device to allow outputs."
        : !host.demo && !service ? "Reopen Crosspoint to reconnect to the tray."
        : ""
    readonly property bool changed: choices !== review.outputs || !review.matches ||
        selection.length !== review.selection.length || selection.some(key => !review.selection.includes(key))
    readonly property string status: {
        if (host.serviceStopped) return "Tray stopped";
        if (host.demo) return "Preview only";
        if (!service) return "Tray unavailable";
        const scope = paused ? "   ·   Scripts paused on this device" : "";
        if (!linked || !review.outputs) return "Access off" + scope;
        if (!review.matches) return "Review changed script, controls or macros" + scope;
        if (host.active !== profile) return "Access saved   ·   Inactive profile" + scope;
        if (!here) return "Switching profiles" + scope;
        if (!accepted) return "Access saved   ·   Awaiting tray confirmation" + scope;
        if (!online) return "Access confirmed   ·   Device unavailable" + scope;
        if (paused) return "Scripts paused on this device";
        if (!outputReport.unlocked) return "Waiting for desktop unlock";
        if (outputReport[unit + "/scriptChecking"]) return "Checking script access…";
        if (running) return outputReport[unit + "/scriptMacro"] ? "Playing   ·   " + outputReport[unit + "/scriptMacro"] : "Running";
        if (outputReport[unit + "/actionError"]) return outputReport[unit + "/actionError"];
        return outputReport[unit + (page === 0 ? "/rowActive" : "/buttonsActive")]
            ? "Access confirmed   ·   Waiting for script" : "Access confirmed   ·   " + prerequisite;
    }
    onIssueChanged: if (issue) confirming = false
    readonly property bool canReview: !busy && !issue && !!choices && !missing && changed
    function reset() {
        confirming = false;
        choices = review.outputs;
        selection = Array.from(review.selection);
        rail.resetPosition();
    }
    onVisibleChanged: if (visible) reset()
    onReviewChanged: reset()
    base: "#152329"

    component Line: Ink {
        width: access.rowWidth
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }
    component Button: Cap { height: 37 }
    ListView {
        id: scroll
        objectName: "scriptGrantList"
        anchors.fill: parent
        anchors.margins: 20
        anchors.bottomMargin: 80
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: !access.visible ? [] : access.confirming ? access.selected : access.review.macros
        header: Column {
            width: access.rowWidth
            spacing: 11
            Line { text: "Live access   /   " + access.deviceName; stamp: true }
            Line {
                text: access.title + "   ·   " + access.profile
                font.pixelSize: 19
                display: true
            }
            Line {
                objectName: "scriptRouteState"
                text: access.status + (access.failure ? "   ·   " + access.failure : "")
                color: access.running ? "#94eed8" : "#ffbc82"
            }
            Trim { width: access.rowWidth }
            Line { text: "Controls"; stamp: true }
            Line {
                text: access.issue || access.review.controls.join("   ·   ")
                objectName: "scriptSources"
            }
            Line { text: access.confirming ? "Allow these outputs" : "Outputs"; stamp: true }
            Row {
                width: access.rowWidth
                spacing: 8
                Repeater {
                    model: ["Keyboard", "Mouse buttons", "Scroll wheel", "Pointer motion"]
                    Button {
                        required property string modelData
                        required property int index
                        readonly property int flag: 1 << index
                        objectName: "scriptOutput" + index
                        width: (access.rowWidth - 24) / 4
                        text: modelData
                        enabled: !access.busy && !access.confirming && !access.issue
                        latched: !!(access.choices & flag)
                        hint: ["Send keyboard keys and shortcuts.", "Send presses and releases of buttons 1–5.",
                               "Scroll vertically, or horizontally in a selected macro.",
                               "Move the desktop pointer by relative steps. The script cannot read its position."][index]
                        onClicked: access.choices ^= flag
                    }
                }
            }
            Line {
                visible: access.confirming
                text: "Allow “" + access.title + "” to send these inputs when this profile is active?" +
                      (access.choices & 8 ? " It can move the pointer immediately." : "")
            }
            Line {
                visible: access.confirming ? access.selection.length > 0 : access.review.macros.length > 0
                text: "Shared macros   /   " + access.selection.length + " selected"
                stamp: true
            }
        }
        delegate: Item {
            required property var modelData
            required property int index
            id: row
            width: access.rowWidth
            height: Math.max(53, labels.height + 10)
            Column {
                id: labels
                width: access.confirming ? parent.width : parent.width - toggle.width - 15
                anchors.verticalCenter: parent.verticalCenter
                Line { width: parent.width; text: row.modelData.name; display: access.confirming }
                Line {
                    width: parent.width
                    text: row.modelData.detail
                    font.pixelSize: 13
                    color: toggle.latched && (access.choices & row.modelData.outputs) !== row.modelData.outputs
                        ? "#ffbc82" : "#b6c5c9"
                }
                Line {
                    objectName: "scriptMacroInputs" + row.index
                    width: parent.width
                    visible: access.confirming
                    text: row.modelData.inputs
                }
            }
            Button {
                id: toggle
                visible: !access.confirming
                objectName: "scriptMacro" + row.index
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 122
                enabled: !!row.modelData.outputs && !access.busy && !access.issue
                latched: access.selection.includes(row.modelData.id)
                text: !row.modelData.outputs ? "Unavailable" : latched ? "Selected" : "Select"
                hint: !row.modelData.outputs ? row.modelData.detail : latched
                      ? "Remove this macro from the script’s permissions."
                      : "Include this exact macro in the review. Select its allowed outputs above."
                onClicked: access.selection = latched
                    ? access.selection.filter(key => key !== row.modelData.id)
                    : access.selection.concat([row.modelData.id])
            }
        }
        footer: Column {
            width: access.rowWidth
            spacing: 11
            topPadding: 10
            Line {
                visible: access.missing
                text: "Select the outputs required by the highlighted macros or deselect those macros."
                color: "#ffbc82"
            }
            Line {
                visible: !access.confirming
                text: "Access follows this saved script, profile and device. Editing the script clears access for every linked profile."
            }
            Line {
                visible: !access.confirming
                text: access.prerequisite + " Pause lasts until you resume or quit the tray. Forget removes this device’s permission for this profile."
                color: "#b6c5c9"
            }
            Line {
                objectName: "scriptLiveLog"
                visible: !!text
                display: true
                font.pixelSize: 13
                text: access.running ? access.outputReport[access.unit + "/scriptLog"] ?? "" : ""
            }
        }
    }
    ListScroll { id: rail; view: scroll }
    Trim { x: 20; width: parent.width - 40; y: parent.height - 68 }
    Item {
        x: 20; y: parent.height - 54
        width: parent.width - 40; height: 37
        Button {
            id: pause
            objectName: "scriptPause"
            width: 145
            text: access.paused ? "Resume scripts" : "Pause scripts"
            enabled: !access.confirming && !access.busy && access.service && (access.paused || !!access.outputReport[access.unit + "/scriptRunning"])
            hint: access.paused ? "Resume scripts across profiles on " + access.deviceName + "."
                                : "Pause scripts across profiles on " + access.deviceName + " until you resume or exit the tray."
            onClicked: access.host.perform(access.unit, access.paused ? "resumeScript" : "stopScript")
        }
        Button {
            id: forget
            objectName: "scriptForget"
            x: pause.width + 8; width: 110
            text: "Forget"
            enabled: !access.confirming && !access.busy && !!access.review.outputs
            hint: "Remove access for “" + access.title + "” on this device and profile. Keep the script and control assignments."
            onClicked: access.permit(0, [])
        }
        // Keep the entire Review target inert on a second click.
        Button {
            id: reviewKey
            objectName: "scriptReview"
            x: forget.x + forget.width + 8; width: 116
            text: "Review…"
            enabled: !access.confirming && access.canReview
            hint: access.issue ||
                (access.missing ? "Check the required macro outputs." : !access.choices ? "Select allowed outputs first."
                 : !access.changed ? "This selection is already saved." : "Review this script and its input permissions.")
            onClicked: {
                access.confirming = true;
                Qt.callLater(() => rail.resetPosition());
            }
        }
        Button {
            id: back
            objectName: "scriptBack"
            x: reviewKey.x + reviewKey.width + 8; width: 95
            text: "Cancel"
            visible: access.confirming
            enabled: !access.busy
            hint: "Return to output selection."
            onClicked: access.confirming = false
        }
        Button {
            objectName: "scriptAllow"
            x: back.x + back.width + 8; width: 135
            text: "Allow outputs"
            visible: access.confirming
            enabled: access.confirming && access.canReview
            orange: enabled
            hint: "Allow the reviewed outputs for “" + access.title + "” on this device and profile."
            onClicked: access.permit(access.choices, access.selection)
        }
    }
}

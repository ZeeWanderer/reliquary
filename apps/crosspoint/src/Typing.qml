pragma ComponentBehavior: Bound
import QtQuick

Well {
    id: panel
    required property Session session
    signal preview(bool keepFocus)
    readonly property string unit: session.selectedDevice.uid
    readonly property bool allowed: !!session.host.output[unit + "/typing"]
    readonly property bool off: session.edits.typing === "off"
    readonly property var output: session.host.output
    readonly property bool listening: !!output[unit + "/listening"]
    radius: 8
    Column {
        x: 10
        y: 10
        width: panel.width - 20
        spacing: 6
        Item {
            width: parent.width
            height: 27
            Ink {
                stamp: true
                text: "On press"
                height: parent.height
            }
            SettingSource {
                anchors.right: parent.right
                session: panel.session
                setting: "typing"
            }
        }
        Row {
            spacing: 3
            Repeater {
                model: ["off", "echo", "ripple"]
                NavigationKey {
                    required property string modelData
                    required property int index
                    objectName: "typing_" + modelData
                    marks: panel.session.marks("typing/" + modelData)
                    text: ["Off", "Echo", "Ripple"][index]
                    hint: ["Disable typing effects.", "Hold a key to light it. Release to fade back to its background.", "Start a wave from the last key pressed."][index]
                    width: Math.floor((panel.width - 26) / 3)
                    height: 40
                    size: 13
                    latched: (panel.session.edits.typing) === modelData
                    onClicked: {
                        if (panel.session.change("typing", modelData) && modelData !== "off")
                            panel.preview(false);
                    }
                }
            }
        }
        EffectTime {
            width: parent.width
            session: panel.session
            field: panel.session.typingFade
            label: panel.session.edits.typing === "ripple" ? "Wave" : "Fade"
            reaction: true
            inactive: panel.off
            onApplied: panel.preview(true)
        }
        Ink {
            width: parent.width
            objectName: "typingStatus"
            height: 88
            wrapMode: Text.WordWrap
            id: status
            text: !panel.session.saved || panel.session.host.saveFailed ? "Unsaved changes. Check the profile and retry saving."
                  : panel.off ? "Typing effects off for this profile."
                  : !panel.session.lit ? "Turn on the background and raise brightness to see this effect."
                  : panel.session.host.demo ? "Type or click a key to preview."
                  : !panel.session.selectedDevice.online ? "Reconnect the keyboard to use this effect."
                  : !panel.session.selectedDevice.identified || panel.session.selectedDevice.unconfirmed || panel.session.selectedDevice.provisional
                      ? "Preview only. Wake the keyboard to confirm its identity."
                  : !panel.session.host.connected ? "Reconnect to the tray to use typing effects."
                  : !panel.session.editingLiveLighting ? "Editing " + panel.session.profile.title + ". " + panel.session.host.active + " stays active."
                  : !panel.session.currentOutput ? panel.session.outputWait
                  : panel.output[panel.unit + "/waitingForKeyboard"] ? "Waiting for the keyboard. Wake it to resume."
                  : panel.output[panel.unit + "/busy"] ? "Applying lighting…"
                  : panel.output[panel.unit + "/error"] ? panel.output[panel.unit + "/status"] || "Check keyboard access and retry."
                  : !panel.allowed && panel.session.outputRequest.active === "typing" ? "Waiting for the keyboard."
                  : !panel.allowed ? "Select " + (panel.session.edits.typing === "echo" ? "Echo" : "Ripple") + " to react to presses in all apps, including password fields."
                  : !panel.output.unlocked ? "Paused until Plasma unlocks."
                  : panel.session.saving === "low" ? "Paused for low battery. Check Power or charge the keyboard."
                  : panel.session.saving ? "Paused while idle. Use the keyboard to resume."
                  : panel.output[panel.unit + "/mode"] !== panel.session.edits.typing ? "Waiting for the selected effect."
                  : panel.listening ? "Responding to presses in all apps. Pauses on lock."
                  : panel.session.typingInterrupted ? "Typing paused. Choose Retry to reconnect keyboard input."
                  : "Waiting for keyboard input to start."
            Help { text: status.truncated ? status.text : "" }
            font.pixelSize: 14
            color: "#c4cdd0"
        }
    }
}

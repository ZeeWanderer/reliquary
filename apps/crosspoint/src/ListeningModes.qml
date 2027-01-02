pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property Session session
    required property bool bypass
    signal back()
    readonly property var descriptions: ({
        gaming: "Direct sound for precise positioning.",
        entertainment: "Early reflections in a small room.",
        sports: "Later reflections in a larger space.",
        off: "Keep stereo direct. Levels and EQ still apply.",
        front: "Place the speakers ahead of you.",
        wide: "Move the speakers out to your sides.",
        traditional: "A front pair with a short room reflection."
    })

    Cap {
        objectName: "backToListen"
        width: 118
        height: 39
        text: "‹  Listen"
        hint: "Return to playback and speaker tests."
        onClicked: panel.back()
    }
    Ink {
        anchors.right: parent.right
        height: 39
        stamp: true
        text: "Listening modes"
    }
    Repeater {
        model: ["surroundRoom", "stereoStage"]
        Item {
            id: group
            required property string modelData
            required property int index
            readonly property var keys: panel.session.profile.listeningModes[modelData]
            readonly property string selected: panel.session.edits[modelData] ?? ""
            readonly property string applied: (panel.session.settingMarks(modelData) & 1)
                ? panel.session.host.output[panel.session.selectedUid + "/listeningMode"] ?? "" : ""
            readonly property string stored: panel.session.stored[panel.session.selectedUid + "/" + modelData] ?? ""
            width: panel.width
            height: (panel.height - 123) / 2
            y: 52 + index * height
            Ink {
                stamp: true
                text: group.index ? "Stereo" : "Multichannel"
            }
            Choice {
                objectName: group.modelData
                destination: panel.session.settingDestination(group.modelData)
                y: 22
                width: group.width - 86
                height: 39
                labels: group.keys.map(k => panel.session.modeLabel(k))
                branchMarks: group.keys.map(key => (key === group.applied ? 1 : 0) | (key === group.stored ? 2 : 0))
                activityHint: group.applied ? panel.session.modeLabel(group.applied) + " on the 7.1 output" : ""
                current: group.keys.indexOf(group.selected)
                hint: group.index ? "For two-channel sources on Crosspoint 7.1." : "For games, surround tests and mixed sources on Crosspoint 7.1."
                onChosen: i => panel.session.change(group.modelData, group.keys[i])
            }
            SettingSource {
                y: 28
                anchors.right: parent.right
                session: panel.session
                setting: group.modelData
            }
            Ink {
                y: 67
                width: group.width
                font.pixelSize: 13
                text: panel.descriptions[group.selected] ?? "Choose a mode."
            }
        }
    }
    Trim { y: parent.height - 69 }
    Ink {
        y: parent.height - 58
        width: parent.width
        color: "#c2cdd0"
        font.pixelSize: 14
        wrapMode: Text.WordWrap
        text: !panel.session.edits.spatial ? "Select Spatial on Listen to use these modes."
            : !panel.session.currentOutput ? panel.session.outputWait
            : panel.bypass ? "Turn off Bypass to hear the active profile."
            : !panel.session.live ? "Choose Start 7.1 output to hear these modes on the active profile."
            : "When stereo and surround play together on Crosspoint 7.1, both use the multichannel room."
    }
}

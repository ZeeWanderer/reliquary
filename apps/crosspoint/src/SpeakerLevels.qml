pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: levels
    required property Session session
    required property bool canTest
    required property string testHelp
    signal test(int channel)
    spacing: 3
    Repeater {
        model: levels.session.channels
        Item {
            id: row
            required property int index
            required property string modelData
            readonly property string field: "trim" + modelData
            width: levels.width
            height: Math.floor((levels.height - 21) / 8)
            NavigationKey {
                objectName: "channel_" + row.modelData
                marks: levels.session.settingMarks(row.field)
                activityHint: marks & 1 ? "channel trim applied on the 7.1 output" : ""
                enabled: levels.canTest
                width: 85
                height: parent.height - 3
                size: 13
                text: row.index === 3 ? "Bass" : levels.session.speakers[row.index]
                hint: enabled ? "Test " + levels.session.speakers[row.index] + " at the current test level. " + levels.testHelp
                              : levels.testHelp
                onClicked: levels.test(row.index)
            }
            Fader {
                id: slider
                objectName: row.field
                x: 91
                width: row.width - 224
                height: parent.height - 3
                destination: levels.session.settingDestination(row.field)
                acceptedValue: levels.session.edits[row.field]
                Accessible.name: levels.session.title(row.field)
                onCommit: value => levels.session.change(row.field, Math.round(value))
            }
            Ink {
                x: row.width - 130
                height: parent.height - 3
                width: 47
                horizontalAlignment: Text.AlignHCenter
                display: true
                font.pixelSize: 13
                text: Math.round(slider.preview) + "%"
            }
            SettingSource {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 78
                height: 33
                setting: row.field
                session: levels.session
            }
        }
    }
}

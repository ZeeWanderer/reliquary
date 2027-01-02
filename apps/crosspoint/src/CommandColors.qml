pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

Item {
    id: panel
    required property Session session
    signal mix(string field, string color)
    signal filter(string category)
    readonly property bool active: !!session.edits.commandLighting
    NavigationKey {
        width: parent.width - 110
        height: 40
        objectName: "commandLighting"
        marks: panel.session.settingMarks("commandLighting")
        latched: panel.active
        text: "Command lighting    /    " + (panel.active ? "On" : "Off")
        hint: "Show these colors on the current shortcuts while this profile is active."
        onClicked: panel.session.change("commandLighting", !panel.active)
    }
    SettingSource {
        anchors.right: parent.right
        y: 2
        width: 100
        height: 36
        session: panel.session
        setting: "commandLighting"
    }
    Item {
        y: 52
        width: parent.width
        height: parent.height - y - 64
        ListView {
            id: swatches
            objectName: "commandSwatches"
            anchors.fill: parent
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            spacing: 5
            model: panel.session.commandColors
            delegate: Row {
                id: row
                required property string modelData
                readonly property string label: panel.session.categoryName(modelData)
                readonly property string hex: panel.session.edits[modelData] ?? "#00ffff"
                readonly property var members: panel.session.gameCommands.filter(field =>
                    panel.session.commandColorField(field) === row.modelData)
                width: panel.width - 18
                height: 42
                spacing: 10
                NavigationKey {
                    width: row.width - shade.width - origin.width - 2 * row.spacing
                    height: 42
                    text: row.label + "    ·    " + row.members.length
                    objectName: "category_" + row.label
                    enabled: row.members.length > 0
                    marks: row.members.some(field => panel.session.settingMarks(field) & 2) ? 2 : 0
                    hint: "Find " + row.label + " commands and their shortcuts."
                    onClicked: panel.filter(row.modelData)
                }
                NavigationKey {
                    id: shade
                    width: Math.min(180, Math.floor(row.width * .34))
                    height: 42
                    objectName: row.modelData
                    marks: panel.session.settingMarks(row.modelData) & 2
                    leftPadding: 28
                    text: row.hex.toUpperCase()
                    hint: "Edit " + row.label + " lighting for this profile."
                    onClicked: panel.mix(row.modelData, row.hex)
                    Rectangle {
                        x: shade.width < 160 ? 7 : 12
                        y: 10 + parent.travel
                        width: 21
                        height: 19
                        color: row.hex
                        border.color: "#14171b"
                        radius: 4
                    }
                }
                SettingSource {
                    y: 3
                    id: origin
                    width: Math.min(117, Math.floor(row.width * .24))
                    height: 36
                    session: panel.session
                    setting: row.modelData
                }
            }
        }
        ListScroll { view: swatches }
    }
    Ink {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 60
        font.pixelSize: 14
        wrapMode: Text.WordWrap
        color: "#d0d7dc"
        text: !panel.session.gameCommands.length ? "Select keys on the board and add a command first." :
              !panel.session.lit ? "Turn on lighting and raise brightness to see these colors." :
              "Colors follow the game shortcuts. Painted keys and groups take priority. Live game events can temporarily replace these colors."
    }
}

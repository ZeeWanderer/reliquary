pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: port
    required property var seat
    required property int slot
    required property var host
    readonly property var colors: ["#baa2ff","#78d4c3","#ffb85e","#f78a86","#89bff6","#d4da79"]
    readonly property color accent: colors[slot%colors.length]
    readonly property var symbols: ["pad","keyboard","mouse"]
    readonly property var captions: ["Gamepad","Keyboard","Mouse"]
    readonly property bool occupied: !!seat
    readonly property bool pending: occupied && seat.pending
    readonly property bool uncertain: occupied && !!(seat.awaiting || seat.unknown)
    Rectangle { visible: (port.slot+1)%port.host.columns!==0; anchors.right: parent.right; height: parent.height; width: 1; color: "#191920" }
    Rectangle {
        visible: port.slot>=port.host.columns
        x: port.slot%port.host.columns===0 ? 12 : 0
        width: parent.width-x-((port.slot+1)%port.host.columns===0 ? 12 : 0)
        height: 1; color: "#17181f"
        Rectangle { y: 1; width: parent.width; height: 1; color: "#0cffffff" }
    }
    AbstractButton {
        x: 10; y: 7; width: parent.width-18; height: port.occupied?52:91
        enabled: port.occupied || port.host.ready
        hoverEnabled: true
        objectName: "port"+port.slot
        Accessible.name: port.occupied ? port.seat.name : "Find a friend"
        ToolTip.visible: hovered && port.occupied
        ToolTip.text: port.occupied ? port.seat.name : ""
        ToolTip.delay: 450
        onClicked: port.occupied?port.host.manage(port.seat):port.host.findFriend()
        background: Rectangle { radius: 7; color: "transparent"; border.color: parent.visualFocus?"#cabaff":"transparent" }
        contentItem: Item {
            Socket {
                id: jack
                accent: port.accent
                x: port.occupied?0:Math.round((parent.width-width)/2)
                y: port.occupied?4:7
                symbol: !port.occupied?"":port.pending || port.uncertain?"wait":port.seat.mask&1?"pad":port.seat.mask&2?"keyboard":port.seat.mask&4?"mouse":"eye"
            }
            Legend {
                visible: !port.occupied; anchors.horizontalCenter: parent.horizontalCenter
                y: 68; text: "Open"; font.weight: Font.Bold
                color: "#cdc7ed"; font.pixelSize: 14
            }
            Column {
                visible: port.occupied
                x: jack.width+7; width: parent.width-x; anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                RosterLine {
                    objectName: "rosterName"
                    width: parent.width; text: port.seat?.name ?? ""
                    color: "#fbf9ff"; font.bold: true
                }
                RosterLine {
                    objectName: "rosterStatus"
                    width: parent.width; height: 14
                    text: port.pending?"PENDING":port.seat?.awaiting?"SYNCING":port.seat?.unknown?"CHECK INPUT":port.seat?.mask?"INPUT ON":"WATCHING"
                    color: port.accent; font.weight: Font.ExtraBold; font.pixelSize: 9; font.letterSpacing: 0.6
                }
            }
        }
    }
    Row {
        id: switches
        visible: port.occupied
        x: 10; y: 68; spacing: 6; width: parent.width-20
        Repeater {
            model: port.pending || !port.occupied?0:3
            Key {
                required property int index
                readonly property bool granted: !!((port.seat?.mask ?? 0)&(1<<index))
                readonly property bool requested: !!((port.seat?.requested ?? 0)&(1<<index))
                readonly property bool waiting: !!((port.seat?.awaiting ?? 0)&(1<<index))
                readonly property bool unknown: !!((port.seat?.unknown ?? 0)&(1<<index))
                enabled: !!((port.host.session.devices ?? 7)&(1<<index))
                objectName: "input"+port.slot+"_"+index
                height: 26; width: Math.floor((switches.width-12)/3)
                glyph: waiting?"wait":port.symbols[index]; corners: 6
                face: granted?port.accent:"#565662"; ink: granted?"#232330":unknown?"#ffca86":"#dedee9"
                hint: !enabled?"Manage "+port.captions[index].toLowerCase()+" in Steam":(waiting?"Waiting for Steam. ":unknown?"Unconfirmed. Check Steam. ":"")+
                      (requested?"Revoke ":"Allow ")+port.captions[index].toLowerCase()
                Accessible.checked: granted
                onClicked: port.host.panel.command({action:"input",target:port.seat.token,device:index,enabled:!requested})
            }
        }
        Key {
            visible: port.pending; width: parent.width-36; height: 26; glyph: port.seat?.url?"link":"wait"
            text: port.seat?.url?"Link":"Creating"; size: 12
            onClicked: port.host.manage(port.seat)
        }
        Key {
            visible: port.pending; width: 30; height: 26; glyph: "close"; hint: "Cancel invite"
            onClicked: port.host.panel.command({action:"remove",target:port.seat.token})
        }
    }
}

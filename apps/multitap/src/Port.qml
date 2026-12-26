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
    Rectangle { x: 8; width: parent.width-16; color:"#15151d"; height:1; y: -1; visible:port.slot>0
        Rectangle { y:1; width:parent.width; height:1; color:"#14ffffff" }
    }
    AbstractButton {
        id: contact
        objectName: "port"+port.slot
        width: switches.x-8; height:parent.height
        onClicked: !port.occupied ? port.host.findFriend() : port.host.manage(port.seat)
        enabled: port.occupied || port.host.ready
        Accessible.name: !port.occupied ? "Find a friend" : port.seat.name
        hoverEnabled: true
        ToolTip {
            visible: contact.hovered && port.occupied && playerName.truncated && !contact.down
            delay: 450
            background: PopupPanel { radius: 7; face: "#292934" }
            contentItem: Legend { text: contact.Accessible.name; color: "#f5f3fb"; font.pixelSize: 13 }
        }
        background: Rectangle { color:"transparent"; radius:8; border.color:parent.visualFocus?"#ceaaff":"transparent" }
        contentItem: Item {
            Legend {
                id: number; x: 10; anchors.verticalCenter:parent.verticalCenter
                text: String(port.slot+1).padStart(2,"0")
                color:"#b1b1c1"; font.pixelSize:12; font.family:"Liberation Mono"; font.bold:true
                style:Text.Sunken; styleColor:"#ff000000"
            }
            Socket {
                id: jack
                x: 36; anchors.verticalCenter:parent.verticalCenter; anchors.verticalCenterOffset:-1
                accent:port.accent
                symbol: !port.occupied?"":port.pending || port.uncertain?"wait":port.seat.mask&1?"pad":port.seat.mask&2?"keyboard":port.seat.mask&4?"mouse":"eye"
            }
            Column {
                x: 102; width:parent.width-x; anchors.verticalCenter:parent.verticalCenter; spacing:3
                RosterLine {
                    id: playerName
                    objectName: "rosterName"
                    width: parent.width; font.pixelSize:16; font.weight:Font.Bold
                    color:!port.occupied?"#c3c2d5":"#faf8ff"; text:!port.occupied?"Open":port.seat.name
                }
                RosterLine {
                    objectName: "rosterStatus"
                    visible: port.occupied; width: parent.width; height:15
                    font.weight:Font.Black; font.pixelSize:10; font.letterSpacing:width<90?0.35:1; color:port.accent
                    text: port.pending?"PENDING":port.seat?.awaiting?"SYNCING":port.seat?.unknown?"CHECK INPUT":port.seat?.mask?"INPUT ON":"WATCHING"
                }
            }
        }
    }
    Row {
        id: switches
        anchors.right: parent.right; anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -2
        spacing: 7
        Repeater {
            model: port.pending?0:3
            Key {
                required property int index
                readonly property bool granted: !!((port.seat?.mask ?? 0)&(1<<index))
                readonly property bool requested: !!((port.seat?.requested ?? 0)&(1<<index))
                readonly property bool waiting: !!((port.seat?.awaiting ?? 0)&(1<<index))
                readonly property bool unknown: !!((port.seat?.unknown ?? 0)&(1<<index))
                enabled: port.occupied && !!((port.host.session.devices ?? 7)&(1<<index))
                objectName: "input"+port.slot+"_"+index
                height: 32; width: 42; opacity: port.occupied?1:0.55
                glyph: waiting?"wait":port.symbols[index]; corners: 6
                face: granted?port.accent:"#565662"; ink: granted?"#232330":unknown?"#ffca86":"#dedee9"
                hint: !enabled?port.captions[index]+" control unavailable in Multitap":(waiting?"Waiting for Steam. ":unknown?"Unconfirmed. Check Steam. ":"")+
                      (requested?"Revoke ":"Allow ")+port.captions[index].toLowerCase()
                Accessible.checked: granted
                onClicked: port.host.panel.command({action:"input",target:port.seat.token,device:index,enabled:!requested})
            }
        }
        Key {
            visible: port.pending; width: 99; height: 32; glyph: port.seat?.url?"link":"wait"
            objectName: "pendingLink"+port.slot
            text: port.seat?.url?"Copy link":"Creating"; size: 13
            enabled: !!port.seat?.url
            onClicked: port.host.panel.copyLink(port.seat.token)
        }
        Key {
            visible: port.pending; width: 34; height: 32; glyph: "close"; hint: "Cancel invite"
            onClicked: port.host.panel.command({action:"remove",target:port.seat.token})
        }
    }
}

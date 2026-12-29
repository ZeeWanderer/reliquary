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
    readonly property bool pending: !!seat?.pending
    readonly property bool uncertain: !!(seat?.awaiting || seat?.unknown)
    readonly property int labelStart: 84
    readonly property int labelWidth: width-labelStart-10
    Rectangle { x: 8; width: parent.width-16; color:"#15151d"; height:1; y: -1; visible:port.slot>0
        Rectangle { y:1; width:parent.width; height:1; color:"#14ffffff" }
    }
    AbstractButton {
        id: contact
        objectName: "port"+port.slot
        width: parent.width; height:parent.height
        containmentMask: QtObject {
            function contains(p: point): bool {
                return p.x>=0 && p.x<contact.width && p.y>=0 && p.y<contact.height &&
                       (p.y<switches.y || p.y>=switches.y+switches.height || p.x<switches.x)
            }
        }
        property string pressedToken
        onPressed: pressedToken = port.seat?.token || ""
        onClicked: {
            if (pressedToken!==(port.seat?.token || "")) return
            if (port.seat) port.host.manage(port.seat)
            else port.host.findFriend()
        }
        enabled: port.occupied || port.host.ready
        Accessible.name: port.seat?.name || "Find a friend"
        hoverEnabled: true
        ToolTip {
            visible: nameHover.hovered && port.occupied && playerName.truncated && !contact.down
            delay: 450
            background: PopupPanel { radius: 7; face: "#292934" }
            contentItem: Legend {
                text: contact.Accessible.name; color: "#f5f3fb"; font.pixelSize: 13
                width: Math.min(implicitWidth, 320); wrapMode: Text.Wrap
            }
        }
        background: Rectangle { color:"transparent"; radius:8; border.color:parent.visualFocus?"#ceaaff":"transparent" }
        contentItem: Item {
            Socket {
                id: jack
                objectName: "socket"
                x: 13; anchors.verticalCenter:parent.verticalCenter; anchors.verticalCenterOffset:-9
                accent:port.accent
                symbol: !port.seat?"":port.pending || port.uncertain?"wait":port.seat.mask&1?"pad":port.seat.mask&2?"keyboard":port.seat.mask&4?"mouse":"eye"
            }
            Recess {
                objectName: "nameplate"
                x: port.labelStart; width: port.labelWidth; height: 30; depth: 3; radius: 6
                anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -21
                liningColor: "#202129"
                Legend {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    text: String(port.slot+1).padStart(2,"0")
                    color: port.accent; font.pixelSize: 13; font.family: "Liberation Mono"; font.bold: true
                    style: Text.Sunken; styleColor: "#ff000000"
                }
                Rectangle {
                    x: 35; anchors.verticalCenter: parent.verticalCenter
                    width: 1; height: 16; color: "#4b4b56"
                }
                RosterLine {
                    id: playerName
                    objectName: "rosterName"
                    x: 45; width: parent.width-x-8; anchors.verticalCenter: parent.verticalCenter
                    font.pixelSize:16; font.weight:Font.Bold
                    color:!port.occupied?"#c3c2d5":"#faf8ff"; text:port.seat?.name ?? "Open"
                    HoverHandler { id: nameHover }
                }
            }
            RosterLine {
                objectName: "rosterStatus"
                visible: port.occupied; width: 81; height: 17
                anchors.horizontalCenter: jack.horizontalCenter; horizontalAlignment: Text.AlignHCenter
                anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 30
                font.weight:Font.Black; font.pixelSize:10; font.letterSpacing:0.65; color:port.accent
                text: port.pending?"PENDING":port.seat?.awaiting?"SYNCING":port.seat?.unknown?
                      (port.seat?.external?"STEAM":"CHECK INPUT"):port.seat?.mask?"INPUT ON":"WATCHING"
            }
        }
    }
    Row {
        id: switches
        x: port.labelStart; width: port.labelWidth
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 20
        spacing: 7
        readonly property int unit: Math.floor((width-2*spacing)/3)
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
                width: index===1 ? switches.width-2*(switches.unit+switches.spacing) : switches.unit
                opacity: port.occupied?1:0.55
                latched: granted
                glyph: waiting?"wait":port.symbols[index]; corners: 6
                face: granted?port.accent:"#565662"; ink: granted?"#232330":unknown?"#ffca86":"#dedee9"
                hint: !enabled?port.captions[index]+" control unavailable in Multitap":(waiting?"Waiting for Steam. ":unknown?"Unconfirmed. Check Steam. ":"")+
                      (requested?"Revoke ":"Allow ")+port.captions[index].toLowerCase()
                Accessible.checkable: true
                Accessible.checked: granted
                // Rows can be reassigned or updated while the button is held.
                property string pressedToken
                property bool pressedRequest
                onPressed: {
                    pressedToken = port.seat?.token || ""
                    pressedRequest = requested
                }
                onClicked: if (port.seat?.token===pressedToken && requested===pressedRequest)
                    port.host.panel.command({action:"input",target:pressedToken,device:index,enabled:!pressedRequest})
            }
        }
        Key {
            visible: port.pending; width: switches.width-switches.unit-switches.spacing
            glyph: port.seat?.url?"link":"wait"
            objectName: "pendingLink"+port.slot
            text: port.seat?.url?"Copy link":"Creating"; size: 13
            enabled: !!port.seat?.url
            onClicked: if (port.seat?.url) port.host.panel.copyLink(port.seat.token)
        }
        Key {
            visible: port.pending; width: switches.unit; glyph: "close"; hint: "Cancel invite"
            property string pressedToken
            onPressed: pressedToken=port.seat?.token || ""
            onClicked: if (port.seat?.token===pressedToken) port.host.panel.command({action:"remove",target:pressedToken})
        }
    }
}

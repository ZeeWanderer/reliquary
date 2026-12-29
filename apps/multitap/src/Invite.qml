pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel

Popup {
    id: dialog
    required property var host
    property string action: ""
    property var contact: ({})
    property string game
    property bool desktop
    readonly property bool sending: action==="invite" || action==="link"
    readonly property bool links: action==="linkOptions"
    readonly property bool pending: action==="pending"
    property string caption: ""
    property string description: ""
    property string confirm: ""
    anchors.centerIn: parent
    width: Math.min(host.width-52,380)
    padding: 23
    modal: true; focus: true
    Overlay.modal: Rectangle {
        radius: dialog.host.framed?Faceplate.CornerRadius:0
        color: "#78080910"
        antialiasing: true
    }
    function validate(session) {
        if (!session.connected || session.game!==game || (links && !session.reserved)) {
            close()
            return
        }
        if (action==="controller" && (contact.next ? !session.gamepad?.canArm || session.gamepad.armed!==contact.enabled :
            contact.live ? !session.gamepad?.canLive :
            (!contact.enabled && !session.gamepad?.detected) || !!(session.gamepad?.selected ?? session.gamepad?.enabled)!==contact.enabled)) close()
        if (pending || action==="guest") {
            const current=session.players.find(s=>s.token===contact.token)
            if (!current) close()
            else if (pending) updatePending(current)
        }
    }
    function updatePending(item) {
        contact=item
        caption="Waiting for "+item.name
        description=host.panel.demo?"This invitation stays inside the demo.":
                    !item.url?"Steam is creating the invitation.":
                    item.submitted?"Steam accepted the chat request. If the message didn’t arrive, you can copy the same link.":
                    "Steam declined the chat request. You can copy the link and share it privately."
        confirm=host.panel.demo?"Simulate join":"Copy link"
    }
    function ask(op,item) {
        action=op; contact=item; game=host.session.game||""; desktop=!!host.session.desktop
        if (op==="controller") {
            const pads=host.session.gamepad
            launchChoice.currentIndex=0
            contact={enabled:!!(pads.selected ?? pads.enabled) || !!pads.armed, live:!!pads.canLive, next:!!pads.canArm}
            caption=contact.next?(contact.enabled?"Cancel sharing?":"Share on next launch?"):
                    contact.live?"Try live sharing?":"Shared controller"
            description=contact.next ? (contact.enabled?
                "The game will start with separate controllers.":
                "Start a Steam game within five minutes. Sharing ends when that game closes.") :
                contact.live?
                "Multitap combines your controls with guests who have gamepad access. This experimental mode needs the first slot in Steam. Start it before connecting controllers and inviting guests.":
                contact.enabled?"Each guest keeps their input permissions if you stop sharing.":
                "Your controllers and guests with gamepad access play as one player until the session ends."
            confirm=contact.next?(contact.enabled?"Cancel sharing":"Share once"):
                    contact.live?"Try live sharing":contact.enabled?"Stop sharing":"Share controller"
        } else if (sending) {
            caption=op==="link"?"Create a guest link?":"Invite "+item.name+"?"
            description=op==="link"?"Anyone with this link can ask to join.":"Send a Remote Play link in Steam chat."
            const missing=["gamepad","keyboard","mouse"].filter((_,i)=>!((host.session.devices ?? 7)&(1<<i)))
            if (missing.length) description+=" Multitap can’t turn off "+missing.join(", ")+" access. Check permissions in Steam before inviting."
            if (host.panel.demo) description="This invitation stays inside the demo."
            confirm=op==="link"?"Create link":"Send invite"
        } else if (links) {
            caption="Guest link"; description=host.panel.demo?"This is a demo link.":"Share this link only with people you trust."
            confirm="Copy link"
        } else if (pending) {
            updatePending(item)
        } else if (op==="guest") {
            caption="Remove "+item.name+"?"; description="This disconnects the guest from the session."; confirm="Remove guest"
        } else {
            caption=op==="quit"?"End session and close?":"End session?"
            description="Disconnect guests and cancel invitations created by Multitap."+
                        (host.people.some(s=>s.external)?" Guests invited through Steam stay connected.":"")
            confirm=op==="quit"?"End and close":"End session"
        }
        open()
    }
    function submit() {
        if (action==="controller") host.panel.command({action:"share",game:game,enabled:!contact.enabled,
                                                     live:contact.live || (launchChoice.visible && launchChoice.currentIndex===1),
                                                     next:contact.next && !contact.enabled})
        else if (sending) host.panel.command({action:action,target:contact.id||"",game:game,desktop:desktop})
        else if (links) host.panel.copyLink("")
        else if (pending && !host.panel.demo) host.panel.copyLink(contact.token)
        else if (action==="guest") host.panel.command({action:"remove",target:contact.token})
        else if (pending) host.panel.command({action:"join",target:contact.token})
        else host.panel.command({action:"end"})
        close()
        if (action==="quit") { host.confirmedClose=true; host.close() }
    }
    background: PopupPanel { radius: 20; face: "#41424e" }
    contentItem: Column {
        spacing: 16
        Legend { text: "///  MULTITAP"; font.italic: true; font.weight: Font.Black; font.pixelSize: 19; color: "#d4c0ff" }
        Legend { text: dialog.caption; width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#f8f8ff"; font.bold: true; font.pixelSize: 22 }
        Legend {
            visible: dialog.sending && dialog.desktop
            text: "This non-Steam game shares your entire desktop, including other windows."
            width: parent.width; wrapMode: Text.WordWrap; color: "#ffd598"; font.bold: true
        }
        Legend {
            readonly property var pads: dialog.host.session.gamepad
            visible: dialog.action==="controller" && !!pads?.detected && !!pads.enabled
            width: parent.width; wrapMode: Text.WordWrap
            color: pads?.active?"#a1eeca":"#ffd598"
            text: pads?.live==="recovering"?"Input paused until Steam reports the same shared pad.":
                  pads?.live==="reorder"?"Sharing paused. The Multitap pad needs Steam slot 1.":
                  pads?.live==="focus"?"Live sharing pauses while the game is in the background.":
                  !pads?.available?"Sharing is on. Return to the game to play.":
                  pads.active?pads.contributors+" controllers are playing as one.":
                  dialog.host.panel.demo?"Give two guests gamepad access to try sharing.":
                  !pads.permitted?"Give guests gamepad access to join in.":
                  pads.controllers<2?"Waiting for the game to see two controllers.":
                  "Waiting for two permitted controllers. Check the controller order in Steam."
        }
        Legend {
            text: dialog.description; textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; color: "#e4dfef"
        }
        Choice {
            id: launchChoice
            objectName: "launchChoice"
            width: parent.width
            Accessible.name: "Controller sharing on the next launch"
            visible: dialog.action==="controller" && !!dialog.contact.next && !dialog.contact.enabled &&
                     !!dialog.host.session.gamepad?.canArmLive
            model: ["Launch adapter only", "Allow temporary Xbox pad"]
        }
        Legend {
            visible: dialog.action==="controller" && !!dialog.contact.next && !dialog.contact.enabled
            width: parent.width; wrapMode: Text.WordWrap; color: "#e4dfef"
            text: launchChoice.visible && launchChoice.currentIndex===1 ?
                "Without the adapter, try a virtual pad. Leave pads disconnected until Connect Pads appears." :
                "Set the launch option in Steam first. Your controller order stays unchanged."
        }
        Legend {
            visible: dialog.links; text: dialog.host.session.link||"Waiting for Steam…"
            width: parent.width; elide: Text.ElideMiddle; textFormat: Text.PlainText; color: "#a1eeca"
        }
        Row {
            spacing: 10
            Key { width: 92; text: "Back"; onClicked: dialog.close() }
            Key {
                objectName: "confirm"
                width: dialog.availableWidth-102; text: dialog.confirm; face: "#b39be7"; ink: "#211834"
                enabled: dialog.links ? !!dialog.host.session.link : !dialog.pending || !!dialog.contact.url
                onClicked: dialog.submit()
            }
        }
        Row {
            spacing: 10
            Key {
                visible: dialog.links || dialog.pending
                text: dialog.links?"Revoke link":"Cancel invite"; ink: "#ffc5ba"
                onClicked: {
                    dialog.host.panel.command({action:dialog.links?"revoke":"remove",target:dialog.contact.token||""})
                    dialog.close()
                }
            }
            Key {
                visible: dialog.links && dialog.host.panel.demo; text: "Simulate join"
                onClicked: { dialog.host.panel.command({action:"arrive"});dialog.close() }
            }
        }
    }
}

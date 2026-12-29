pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: page
    required property Window host
    signal back()
    readonly property var snapshot: host.session.steamOrder || {}
    readonly property var pads: host.session.gamepad || {}
    property bool nativePage: false
    readonly property bool gameControl: nativePage && !!pads.canHandoff
    readonly property var rows: gameControl ? pads.order || [] : snapshot.rows || []
    readonly property bool hasLayout: !gameControl && rows.some(row=>row.unassigned) && Number(host.session.game)>0
    property bool openedLayout: false
    onHasLayoutChanged: if (!hasLayout) openedLayout=false
    function swap(from,to,revision) {
        if (revision!==token || gameControl || !snapshot.movable) return
        host.panel.command({action:"swap",game:host.session.game,token:revision,from:from,to:to})
        source=-1
    }
    onGameControlChanged: source=-1
    readonly property string token: snapshot.token || ""
    property int source: -1
    onTokenChanged: source=-1
    onVisibleChanged: {
        source=-1
        openedLayout=false
        nativePage=visible && (!!pads.handoff || !host.session.canOrder)
    }
    Timer {
        running: page.visible && !page.gameControl && !!page.host.session.canOrder && !!page.Window.window?.active
        interval: 1500; triggeredOnStart: true; repeat: true
        onTriggered: page.host.panel.command({action:"order",game:page.host.session.game})
    }
    function modelName(type) {
        return ({31:"Xbox 360",32:"Xbox One",33:"PS3",34:"PS4",38:"Switch Pro",45:"DualSense"})[type] || "Gamepad"
    }
    Legend {
        x: 30; y: 68; text: page.gameControl?"GAME CONTROL":"STEAM CONTROLLERS"
        font.pixelSize: 12; font.letterSpacing: 1.35; font.weight: Font.Black; color: "#e1e1ec"
        style: Text.Sunken; styleColor: "#72000000"
    }
    Legend {
        anchors.right: parent.right; anchors.rightMargin: 32; y: 66
        color: "#d4c4f4"; font.bold: true; font.pixelSize: 14
        text: page.gameControl?"Separate":(page.snapshot.connected>=0 ? page.snapshot.connected+" connected  ·  " : "")+
              (page.snapshot.visible ?? 0)+" assigned"
    }
    Recess {
        x: 26; y: 92; width: parent.width-52; height: 244; liningColor: "#24252e"
        ListView {
            id: list
            anchors.fill: parent; anchors.margins: 7
            clip: true; interactive: false; model: page.rows.length
            delegate: Item {
                id: row
                required property int index
                readonly property var pad: page.rows[index] || {}
                readonly property bool selected: page.source===index
                width: list.width-14; height: 46
                Legend {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    font.family: "Liberation Mono"; font.bold: true; color: "#c7b4f3"
                    text: row.pad.unassigned?"—":String(row.index+1).padStart(2,"0")
                }
                RosterLine {
                    x: 48; width: parent.width-(quick.visible?274:row.pad.unassigned?234:page.gameControl?198:166); anchors.verticalCenter: parent.verticalCenter
                    color: row.pad.number || page.gameControl?"#f6f4ff":"#aaaabd"; font.bold: !!row.pad.number || page.gameControl
                    text: page.gameControl ? (row.pad.local?"Host":row.pad.player ?
                          page.host.people[row.pad.player-1]?.name || "Guest":"Unknown") :
                          row.pad.number?page.modelName(row.pad.type)+"  ·  Controller "+row.pad.number:"Empty"
                }
                Key {
                    id: quick
                    objectName: "firstSlot"+row.index
                    anchors.right: parent.right; anchors.rightMargin: 114; anchors.verticalCenter: parent.verticalCenter
                    width: 106
                    visible: !page.gameControl && !!page.snapshot.movable && !row.pad.unassigned &&
                             row.index>0 && !!row.pad.number && page.source<0
                    face: "#b499ed"; ink: "#281f3e"; text: "Make first"
                    property string pressedToken
                    onPressed: pressedToken=page.token
                    onClicked: page.swap(row.index,0,pressedToken)
                }
                Key {
                    objectName: "drivePad"+row.index
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 136
                    visible: page.gameControl && row.index>0
                    readonly property bool current: !!row.pad.generation && page.pads.handoff===row.pad.generation
                    enabled: current || (!!row.pad.permitted && !!page.rows[0]?.permitted)
                    face: "#b499ed"; ink: "#281f3e"; text: current?"Take back":enabled?"Give control":"Blocked"
                    property int identity
                    property int destination
                    property bool restore
                    property string instance
                    onPressed: {
                        identity=row.pad.generation; destination=page.rows[0].generation
                        restore=current; instance=page.pads.instance
                    }
                    onClicked: if (page.gameControl && instance===page.pads.instance &&
                                    identity===row.pad.generation && restore===current)
                        page.host.panel.command({action:"handoff",game:page.host.session.game,
                                                slot:current?0:row.index+1,generation:identity,primary:destination,instance:instance})
                }
                Key {
                    objectName: "moveSlot"+row.index
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 108; latched: row.selected
                    visible: !page.gameControl && !!page.snapshot.movable && !row.pad.unassigned && (!!row.pad.number || page.source>=0)
                    face: row.selected?"#b499ed":"#565662"; ink: row.selected?"#281f3e":"#eeeef9"
                    text: row.selected?"Cancel":page.source<0?"Move":row.pad.number?"Swap":"Move here"
                    Accessible.name: text+" · Slot "+(row.index+1)
                    property string pressedToken
                    property int pressedSource
                    onPressed: { pressedToken=page.token; pressedSource=page.source }
                    onClicked: {
                        if (page.token!==pressedToken || page.source!==pressedSource) return
                        if (page.source<0) { page.source=row.index; return }
                        if (!row.selected) page.swap(pressedSource,row.index,pressedToken)
                        page.source=-1
                    }
                }
                Legend {
                    anchors.right: parent.right; anchors.rightMargin: page.hasLayout?122:22; anchors.verticalCenter: parent.verticalCenter
                    visible: !!row.pad.unassigned; text: "No slot"; color: "#f0d4a0"; font.bold: true
                }
                Key {
                    objectName: "padLayout"+row.index
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 108; visible: page.hasLayout && !!row.pad.unassigned
                    text: "Layout"; face: "#565662"; ink: "#eeeef9"
                    property string revision
                    onPressed: revision=page.token
                    onClicked: if (revision===page.token && /^[1-9][0-9]{0,7}$/.test(page.host.session.game))
                        page.openedLayout=Qt.openUrlExternally("steam://currentcontrollerconfig/"+page.host.session.game)
                }
                Rectangle { y: 45; width: parent.width; height: 1; color: "#191920"; visible: row.index+1<list.count }
            }
        }
        ScrollGrip { anchors.fill: parent; view: list }
        Legend {
            visible: !list.count; anchors.centerIn: parent; color: "#cecedc"
            text: !page.token?"Checking controllers…":page.snapshot.connected===0?"No controllers connected":"No assigned gamepads"
        }
    }
    Legend {
        x: 34; y: 355; width: parent.width-68; color: "#f6f4ff"
        font.pixelSize: 15; font.bold: true; wrapMode: Text.WordWrap
        text: page.gameControl ? (page.pads.driving ? "Controller "+page.pads.driving+" has control." :
              page.pads.handoff ? "Return to the game to confirm control." : "Choose who controls player one.") :
              page.source>=0 ? "Choose a destination for slot "+(page.source+1)+"." :
              page.snapshot.message || (!page.token ? "Reading Steam controllers…" :
              !page.snapshot.groupReady ? "Start Remote Play Together to change the order." :
              !page.snapshot.movable ? "This Steam version only supports viewing the order." :
              !page.snapshot.visible ? "Steam hasn’t assigned any gamepad slots." :
              "Make first gives a controller slot 1. Move selects any slot.")
    }
    Legend {
        x: 34; y: 401; width: parent.width-68; color: "#cecedc"
        font.pixelSize: 14; wrapMode: Text.WordWrap
        text: page.gameControl ? "Only the chosen pad drives player one. Take back restores the original controls. Steam slots stay unchanged." :
              page.hasLayout ? (page.openedLayout ? "In Edit Layout, add a Gamepad command such as View/Back to a spare button. Keep existing actions. Refocus the game, then check here." :
              "Open Layout for the pad with no slot. Add a Gamepad command to a spare button, then check here for its Steam slot.") :
              page.pads.canHandoff ? "If Steam’s order doesn’t change who plays, use Game control to pass player one." :
              "Only emulated gamepads have Steam slots. Games using native Steam Input can read other controllers and use a different order."
    }
    CaseKey {
        objectName: "undoOrder"; text: "Undo"
        x: 139; centerY: parent.height-45; width: 91
        visible: !page.gameControl && page.snapshot.undoFrom>=0 && !!page.snapshot.movable
        property string revision
        onPressed: revision=page.token
        onClicked: page.swap(page.snapshot.undoFrom,page.snapshot.undoTo,revision)
    }
    CaseKey {
        objectName: "handoffPage"; text: page.gameControl?"Steam slots":"Game control"
        visible: !!page.pads.canHandoff && !!page.host.session.canOrder
        x: 240; centerY: parent.height-45; width: 154
        onClicked: page.nativePage=!page.gameControl
    }
    CaseKey {
        x: 34; centerY: parent.height-45; width: 95
        objectName: "steamBack"; text: "Back"; onClicked: page.back()
    }
}

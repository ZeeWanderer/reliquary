pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Reliquary.Desktop
import Multitap.Panel

ApplicationWindow {
    id: win
    required property var panel
    readonly property var session: panel.session
    readonly property var people: session.players || []
    readonly property bool ownsSession: !!session.reserved || people.some(s=>!s.external)
    readonly property bool friendsOnly: !!session.connected &&
        (session.sessions===false || (!!session.desktop && session.desktopSharing===false))
    readonly property bool ready: !!session.ready
    readonly property int pending: people.filter(p=>p.pending).length
    readonly property int activeCount: people.length-pending
    readonly property int margin: 26
    readonly property int footerCenter: height-40
    readonly property bool framed: placement.framed
    readonly property int bankWidth: Math.floor((width-2*margin-20)*0.504)
    property bool confirmedClose: false
    property int previousCount: -1
    WindowPlacement { id: placement }
    minimumWidth: 796
    minimumHeight: 500
    flags: Qt.Window | Qt.FramelessWindowHint
    title: panel.demo?"Multitap · Demo":"Multitap"
    color: "transparent"; background: null
    visible: false
    font.family: "Lato"; font.pixelSize: 15
    palette.highlight: "#675583"; palette.base: "#353540"; palette.text: "#f6f4ff"
    palette.window: "#32323d"; palette.windowText: "#eeeef6"; palette.buttonText: "#eeeef6"
    Component.onCompleted: placement.open(win,panel.demo?"":"panel",Qt.size(882,648))
    onPeopleChanged: {
        // Start with the first guest. Reveal a new arrival without moving friends.
        if (previousCount>=0 && people.length>previousCount)
            Qt.callLater(function() {
                if (people.length) players.positionViewAtIndex(people.length-1,ListView.Contain)
            })
        previousCount=session.connected ? people.length : -1
    }
    onSessionChanged: if (sheet?.showing) sheet.item.validate(session)
    function settings(order=false) {
        const window=preferences.get()
        if (order && window.canOrder) {
            window.checking=false
            window.ordering=true
        }
        window.showNormal()
        if (Qt.platform.pluginName==="xcb") window.raise()
        window.requestActivate()
    }
    function manage(seat) { sheet.get().ask(seat.pending?"pending":"guest",seat) }
    function contact(friend) {
        const current=people.find(s=>s.id===friend.id)
        if (current) manage(current)
        else if (ready) sheet.get().ask("invite",friend)
    }
    function findFriend() { directory.find() }
    function message(s) { info.text=s; toast.open(); timer.restart() }
    onClosing: event => {
        if (!panel.demo && !confirmedClose && ownsSession) {
            event.accepted=false
            sheet.get().ask("quit",{})
        } else if (preferences.showing) preferences.item.close()
    }
    Shortcut { sequence: "Ctrl+,"; enabled: !sheet.showing && !directory.picking; onActivated: win.settings() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: if (!sheet.showing) win.findFriend() }
    Shortcut { sequences: [StandardKey.Quit]; onActivated: win.close() }
    Connections {
        target: win.panel
        function onNotice(message: string) { win.message(message) }
    }
    Housing {
        host: win; framed: win.framed
        anchors.fill: parent; footerCenter: win.footerCenter
        onMinimize: placement.minimize()
        onMaximize: placement.toggleMaximized()
    }
    Legend {
        x: 191; y: 26; visible: win.panel.demo
        text: "DEMO"; color: "#c9c8da"
        font.pixelSize: 11; font.weight: Font.Bold; font.letterSpacing: 1
    }
    CompatibilityLight {
        id: lamp; host: win
        x: parent.width-218; y: 15; width: 38; height: 38
    }
    ConsoleDisplay {
        host: win
        x: win.margin; y: 62; width: win.width-2*x; height: 53
    }
    Legend {
        x: win.margin+4; y: mode.y+10
        visible: !slotKey.visible
        text: "GAMEPAD MODE"; color: "#e1e1eb"
        font.pixelSize: 12; font.letterSpacing: 1.45; font.weight: Font.Black
        style: Text.Sunken; styleColor: "#82000000"
    }
    // Looking at the console is enough to catch a missing slot, even before
    // inviting anyone. Leave a focused game alone. The order page refreshes
    // its own snapshot while open.
    Timer {
        running: win.active && slotKey.checking && !preferences.showing
        interval: 2500; triggeredOnStart: true; repeat: true
        onTriggered: win.panel.command({action:"order",game:win.session.game})
    }
    CaseKey {
        id: slotKey
        objectName: "missingSlot"
        readonly property bool checking: win.panel.checkSlots && !mode.shared && !!win.session.canOrder &&
                                         Number(win.session.game)>0 && !win.session.desktop
        visible: checking && !!win.session.steamOrder?.rows?.some(pad=>pad.unassigned)
        x: win.margin+4; centerY: mode.y+19; width: Math.min(146,mode.x-x-12)
        text: "No slot"; glyph: "pad"; ink: "#ffdb9e"
        hint: "A controller has no Steam slot. Check controller order."
        onClicked: win.settings(true)
    }
    PadMode {
        id: mode
        x: bank.x+bank.width-width; y: 131; width: 212; height: 39
        shared: !!(win.session.gamepad?.selected ?? win.session.gamepad?.enabled) || !!win.session.gamepad?.armed
        delivering: !!win.session.gamepad?.active && !!win.session.gamepad?.available
        interrupted: !!win.session.gamepad?.issue || win.session.gamepad?.live==="reorder"
        available: shared || !!win.session.gamepad?.detected || !!win.session.gamepad?.canLive || !!win.session.gamepad?.canArm
        onChangeRequested: sheet.get().ask("controller",{})
    }
    Recess {
        id: bank
        x: win.margin; y: mode.y+48; width: win.bankWidth
        height: win.height-y-77; radius: 14; liningColor: "#2c2d37"
        ListView {
            id: players
            objectName: "players"
            anchors.fill: parent; anchors.margins: 5; anchors.leftMargin: 7; anchors.rightMargin: 18
            clip: true; boundsBehavior: Flickable.StopAtBounds
            readonly property int rows: Math.max(1,Math.floor(height/90))
            // ListView estimates the extent from delegates as they enter.
            // Whole-pixel rows keep it constant during a wheel movement.
            readonly property int rowHeight: Math.floor(height/rows)
            model: Math.max(4,rows,win.people.length)
            delegate: Port {
                required property int index
                width: players.width; height: players.rowHeight
                host: win; seat: win.people[index] || null; slot: index
            }
            onCountChanged: Qt.callLater(returnToBounds)
            onHeightChanged: Qt.callLater(returnToBounds)
        }
        ScrollGrip { objectName: "playerScroll"; anchors.fill: parent; view: players }
    }
    Directory {
        id: directory; host: win
        x: bank.x+bank.width+20; y: mode.y
        width: win.width-x-win.margin; height: bank.height+48
    }
    CaseKey {
        objectName: "settings"
        x: win.margin+10; centerY: win.footerCenter
        glyph: "settings"; hint: "Settings  ·  Ctrl+,"; Accessible.name: "Settings"
        onClicked: win.settings()
    }
    CaseKey {
        objectName: "steamPanel"
        x: win.margin+70; centerY: win.footerCenter
        text: "Steam panel"; glyph: "panel"; hint: "Open Remote Play Together in Steam"
        enabled: !!win.session.steamPanel
        onClicked: win.panel.command({action:"panel", game:win.session.game})
    }
    CaseKey {
        objectName: "link"
        x: win.width-win.margin-70-width; centerY: win.footerCenter
        glyph: "link"; text: win.session.reserved?(win.session.link?"Link ready":"Creating…"):"Guest link"
        enabled: win.ready
        onClicked: sheet.get().ask(win.session.reserved?"linkOptions":"link",{})
    }
    CaseKey {
        objectName: "end"
        x: win.width-win.margin-10-width; centerY: win.footerCenter
        glyph: "power"; hint: "End session"; ink: enabled?"#fff0df":"#c4a7b0"
        face: enabled?"#b34449":"#494956"
        enabled: win.ownsSession
        onClicked: sheet.get().ask("end",{})
    }
    PopupLoader {
        id: preferences
        sourceComponent: SettingsWindow { host: win; light: lamp }
    }
    Repeater {
        model: [Qt.LeftEdge,Qt.RightEdge,Qt.TopEdge,Qt.BottomEdge,Qt.BottomEdge|Qt.RightEdge]
        ResizeHandle {
            host: win
            x: diagonal ? parent.width-28 : horizontal ? (isLeft ? 0 : parent.width-8) : 36
            y: diagonal ? parent.height-28 : horizontal ? 40 : isTop ? 0 : parent.height-10
            width: diagonal ? 22 : horizontal ? 8 : parent.width-72
            height: diagonal ? 22 : horizontal ? parent.height-80 : 10
            enabled: win.framed
        }
    }
    PopupLoader {
        id: sheet
        sourceComponent: Invite { host: win; parent: win.contentItem }
    }
    Popup {
        id: toast
        x: bank.x+6; width: bank.width-12; padding: 12
        // Leave the directory actions reachable even at minimum height.
        y: win.session.connected ? win.height-height-78 : bank.y+(bank.height-height)/2
        background: PopupPanel { radius: 9; face: "#252531" }
        contentItem: Legend { id: info; color: "#eeeefa"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
        Timer { id: timer; interval: 3800; onTriggered: toast.close() }
    }
}

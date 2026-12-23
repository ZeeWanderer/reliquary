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
    readonly property bool friendsOnly: !!session.connected &&
        (session.sessions===false || (!!session.desktop && session.desktopSharing===false))
    readonly property bool ready: !!session.ready
    readonly property int pending: people.filter(p=>p.pending).length
    readonly property int activeCount: people.length-pending
    readonly property int columns: Math.max(3,Math.floor((width-54)/132))
    readonly property int needed: Math.max(1,Math.ceil(people.length/columns))
    // Includes the display, divider, search, three friend rows and bottom keys.
    readonly property int reservedHeight: 442
    readonly property int rowHeight: 108
    readonly property int footerHeight: 71
    readonly property int footerCenter: height - Math.round((footerHeight + Faceplate.CaseDrop) / 2)
    readonly property int room: Math.max(1,Math.floor((height-reservedHeight)/rowHeight))
    readonly property int largest: Math.min(needed,room)
    property int preferredRows: 0
    readonly property int rows: Math.min(largest,preferredRows||largest)
    readonly property bool more: needed>rows
    WindowPlacement { id: placement; manual: false }
    property alias userSized: placement.manual
    property int previousCount: -1
    property bool confirmedClose: false
    readonly property size available: WindowFit.available(win.screen)
    minimumWidth: 450
    minimumHeight: Math.min(available.height, reservedHeight + rowHeight)
    flags: Qt.Window | Qt.FramelessWindowHint
    title: panel.demo?"Multitap · Demo":"Multitap"
    color: "transparent"; background: null
    visible: false
    font.family: "Lato"; font.pixelSize: 15
    palette.highlight: "#675583"; palette.base: "#353540"; palette.text: "#f6f4ff"
    palette.window: "#32323d"; palette.windowText: "#eeeef6"; palette.buttonText: "#eeeef6"
    function fitRows() {
        if (userSized || !placement.framed) return
        const opening=WindowFit.opening(win,464,782)
        const cap=Math.max(minimumHeight,available.height-48)
        height=Math.min(cap,Math.max(Math.min(782,opening.height),reservedHeight+needed*rowHeight))
    }
    onNeededChanged: Qt.callLater(fitRows)
    onAvailableChanged: Qt.callLater(fitRows)
    onPeopleChanged: {
        if (!session.connected) return
        if (previousCount>=0 && people.length>previousCount)
            Qt.callLater(function() {
                if (more) grid.positionViewAtIndex(people.length-1,GridView.Contain)
            })
        previousCount=people.length
    }
    // A first Wayland configure can restore the size requested at show().
    // Size a demo from its initial roster before mapping its first frame.
    // Live startup always opens immediately while Steam connects.
    function openPanel() {
        if (visible || (panel.demo && !session.connected && !session.reason)) return
        width=Math.min(464,WindowFit.opening(win,464,782).width)
        fitRows()
        placement.open(win, panel.demo ? "" : "panel", Qt.size(width,height))
    }
    Component.onCompleted: openPanel()
    onSessionChanged: {
        if (!visible) Qt.callLater(openPanel)
        if (sheet?.showing) sheet.item.validate(session)
    }
    function manage(seat) { sheet.get().ask(seat.pending?"pending":"guest",seat) }
    function contact(friend) {
        const current=people.find(s=>s.id===friend.id)
        if (current) manage(current)
        else if (ready) sheet.get().ask("invite",friend)
    }
    function findFriend() { directory.find() }
    function adjust(n) { preferredRows=Math.max(1,Math.min(largest,n)) }
    function automatic() { preferredRows=0; userSized=false; fitRows() }
    function message(s) { info.text=s; toast.open(); timer.restart() }
    onClosing: event => {
        if (!panel.demo && !confirmedClose && (people.length || session.reserved)) {
            event.accepted=false
            sheet.get().ask("quit",{})
        }
    }
    Shortcut { sequences: [StandardKey.Find]; onActivated: if (!sheet.showing) win.findFriend() }
    Shortcut { sequences: [StandardKey.Quit]; onActivated: win.close() }
    Connections {
        target: win.panel
        function onNotice(message: string) { win.message(message) }
    }
    Housing { anchors.fill: parent; footerCenter: win.footerCenter }
    Legend {
        x: 191; y: 26; visible: win.panel.demo
        text: "DEMO"; color: "#c9c8da"
        font.pixelSize: 11; font.weight: Font.Bold; font.letterSpacing: 1
    }
    MouseArea {
        x: 10; y: 8; width: parent.width-108; height: 49
        onPressed: win.startSystemMove()
        onDoubleClicked: win.automatic()
    }
    CompatibilityLight {
        host: win
        x: parent.width-218; y: 15; width: 38; height: 38
    }
    Key {
        objectName: "minimizeButton"
        x: parent.width-96; y: 20; width: 30; height: 26; corners: 10
        glyph: "minimize"; hint: "Minimize"; onClicked: placement.minimize()
    }
    Key {
        objectName: "closeButton"
        x: parent.width-58; y: 20; width: 30; height: 26; corners: 10; ink: "#ffb3ac"
        glyph: "close"; hint: "Close"; onClicked: win.close()
    }
    Rectangle {
        id: screen
        x: 24; y: 61; width: parent.width-48; height: 51; radius: 12
        gradient: Gradient {
            GradientStop { position: 0; color: "#0b0b0f" }
            GradientStop { position: 0.08; color: "#202128" }
            GradientStop { position: 0.94; color: "#202128" }
            GradientStop { position: 1; color: "#595a64" }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: 5; radius: 8; border.color: "#080e13"
            gradient: Gradient {
                GradientStop { position: 0; color: "#080f13" }
                GradientStop { position: 0.23; color: "#131f23" }
                GradientStop { position: 1; color: "#19262c" }
            }
            Rectangle {
                anchors.fill: parent; anchors.margins: 1; radius: 7
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "#03ffffff" }
                    GradientStop { position: 0.09; color: "#0fffffff" }
                    GradientStop { position: 0.54; color: "#00ffffff" }
                }
            }
        }
        Row {
            x: 20; anchors.verticalCenter: parent.verticalCenter; spacing: 2; height: 22
            Repeater {
                model: [4,9,14,7,11,20,8,5]
                Rectangle {
                    required property int modelData
                    anchors.verticalCenter: parent.verticalCenter
                    width: 2; height: win.activeCount?modelData:3; color: "#98efb7"
                }
            }
        }
        Legend {
            anchors.verticalCenter: parent.verticalCenter; x: 65; width: count.x-x-8
            font.family: "Liberation Mono"; font.pixelSize: 18; font.bold: true
            elide: Text.ElideRight; color: "#a6f9ca"; textFormat: Text.PlainText
            text: (win.session.title || "Connecting…").toUpperCase()
        }
        Legend {
            id: count
            anchors.verticalCenter: parent.verticalCenter; anchors.right: parent.right; anchors.rightMargin: 20
            font.family: "Liberation Mono"; font.pixelSize: 12; font.bold: true
            color: win.session.desktop?"#ffbb86":"#a6f9ca"
            text: win.session.waiting?"WAIT":win.friendsOnly?"FRIENDS ONLY":win.session.desktop?"DESKTOP":win.activeCount?win.activeCount+(win.activeCount===1?" GUEST":" GUESTS"):win.ready?"READY":"IDLE"
        }
        Column {
            anchors.centerIn: parent
            Repeater { model: 12; Rectangle { height: 1; width: screen.width-18; color: "#0ca8cbba" } }
            spacing: 2
        }
        AbstractButton {
            id: gameDisplay
            objectName: "gameDisplay"
            anchors.fill: parent; anchors.margins: 5
            enabled: !!win.session.steamPanel
            focusPolicy: Qt.TabFocus
            Accessible.name: "Open Remote Play Together in Steam"
            onClicked: win.panel.command({action:"panel", game:win.session.game})
            HoverHandler { id: pointer; enabled: gameDisplay.enabled; cursorShape: Qt.PointingHandCursor }
            background: Rectangle {
                visible: gameDisplay.visualFocus
                radius: 8; color: "transparent"; border.color: "#a6f9ca"
            }
            ToolTip {
                visible: pointer.hovered && !gameDisplay.down && !toast.visible
                delay: 550
                background: PopupPanel { radius: 7; face: "#292934" }
                contentItem: Legend { text: gameDisplay.Accessible.name; color: "#f5f3fb"; font.pixelSize: 13 }
            }
        }
    }
    Legend {
        x: 29; y: 120; font.weight: Font.Bold; font.pixelSize: 11; font.letterSpacing: 1.2
        color: "#d1d1df"
        text: "PLAYERS"+(win.more?"   "+(grid.firstSlot+1)+"–"+Math.min(grid.firstSlot+win.rows*win.columns,win.people.length)+" / "+win.people.length:"")+
              (win.pending?"    "+win.pending+" PENDING":"")
    }
    AbstractButton {
        anchors.right: parent.right; anchors.rightMargin: 28; y: 112; height: 31; width: 88
        visible: win.preferredRows!==0 || win.userSized
        text: "Auto fit"
        contentItem: Legend { text: parent.text; color: "#d0baff"; font.bold: true; font.pixelSize: 13; horizontalAlignment: Text.AlignRight; verticalAlignment: Text.AlignVCenter }
        onClicked: win.automatic()
    }
    Recess {
        id: bank
        x: 24; y: 144; width: parent.width-48; height: win.rows*win.rowHeight+4
        radius: 15
        GridView {
            id: grid
            objectName: "players"
            anchors.fill: parent; anchors.margins: 2; anchors.rightMargin: win.more?19:2
            clip: true; boundsBehavior: Flickable.StopAtBounds
            cellWidth: Math.floor(width/win.columns); cellHeight: win.rowHeight
            pixelAligned: false
            model: win.needed*win.columns
            readonly property int firstSlot: Math.max(0,Math.round((contentY-originY)/cellHeight))*win.columns
            delegate: Port {
                required property int index
                width: grid.cellWidth; height: grid.cellHeight
                host: win; seat: win.people[index] || null; slot: index
            }
            onCountChanged: Qt.callLater(returnToBounds)
            onHeightChanged: Qt.callLater(returnToBounds)
        }
        ScrollGrip { objectName: "playerScroll"; anchors.fill: parent; view: grid }
    }
    MouseArea {
        id: splitter
        objectName: "divider"
        x: 24; y: bank.y+bank.height; width: bank.width; height: 22
        hoverEnabled: true; preventStealing: true
        cursorShape: win.largest>1?Qt.SplitVCursor:Qt.ArrowCursor
        property real startY
        property int startRows
        Accessible.role: Accessible.Slider
        Accessible.name: "Player rows"
        Accessible.onIncreaseAction: win.adjust(win.rows+1)
        Accessible.onDecreaseAction: win.adjust(win.rows-1)
        activeFocusOnTab: true
        Keys.onUpPressed: win.adjust(win.rows-1)
        Keys.onDownPressed: win.adjust(win.rows+1)
        Keys.onPressed: event => {
            if (event.key===Qt.Key_Home) win.adjust(1)
            else if (event.key===Qt.Key_End) win.automatic()
            else return
            event.accepted=true
        }
        onPressed: e => { startY=mapToItem(win.contentItem,e.x,e.y).y; startRows=win.rows }
        onPositionChanged: e => {
            if (!pressed) return
            const delta=mapToItem(win.contentItem,e.x,e.y).y-startY
            if (Math.abs(delta)>8) win.adjust(startRows+Math.round(delta/win.rowHeight))
        }
        onDoubleClicked: win.automatic()
        ToolTip.visible: containsMouse && !pressed
        ToolTip.delay: 600; ToolTip.text: "Drag to resize rows · Double-click for automatic sizing"
        Column {
            anchors.centerIn: parent; spacing: 2
            Repeater {
                model: 3
                Rectangle {
                    width: 62; height: 2; radius: 1; color: "#17171e"
                    Rectangle {
                        width: parent.width; height: 1; radius: 0.5
                        color: splitter.containsMouse || splitter.activeFocus ? "#cfbcff" : "#777884"
                    }
                }
            }
        }
    }
    Directory {
        id: directory; host: win
        x: 24; y: splitter.y+splitter.height
        width: bank.width; height: win.height-y-win.footerHeight
    }
    Key {
        objectName: "link"
        x: 32; y: win.footerCenter - Math.round((height+Faceplate.KeyDrop)/2)
        width: 130; height: 34; corners: 18
        glyph: "link"; text: win.session.reserved?(win.session.link?"Link ready":"Creating…"):"Guest link"
        enabled: win.ready
        onClicked: sheet.get().ask(win.session.reserved?"linkOptions":"link",{})
    }
    Key {
        objectName: "end"
        x: parent.width-119; y: win.footerCenter - Math.round((height+Faceplate.KeyDrop)/2)
        width: 87; height: 34; corners: 18
        glyph: "power"; text: "End"; ink: "#ffb8b7"
        enabled: win.people.length>0 || !!win.session.reserved
        onClicked: sheet.get().ask("end",{})
    }
    Repeater {
        model: [Qt.LeftEdge,Qt.RightEdge,Qt.TopEdge,Qt.BottomEdge,Qt.BottomEdge|Qt.RightEdge]
        ResizeHandle {
            host: win
            x: diagonal ? parent.width-28 : horizontal ? (isLeft ? 0 : parent.width-8) : 36
            y: diagonal ? parent.height-28 : horizontal ? 40 : isTop ? 0 : parent.height-10
            width: diagonal ? 22 : horizontal ? 8 : parent.width-72
            height: diagonal ? 22 : horizontal ? parent.height-80 : 10
            onResizeStarted: win.userSized = true
        }
    }
    PopupLoader {
        id: sheet
        sourceComponent: Invite { host: win; parent: win.contentItem }
    }
    Popup {
        id: toast
        x: 32; width: win.width-64; padding: 12
        // Leave the directory actions reachable even at minimum height.
        y: win.session.connected ? win.height-height-78 : bank.y+(bank.height-height)/2
        background: PopupPanel { radius: 9; face: "#252531" }
        contentItem: Legend { id: info; color: "#eeeefa"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
        Timer { id: timer; interval: 3800; onTriggered: toast.close() }
    }
}

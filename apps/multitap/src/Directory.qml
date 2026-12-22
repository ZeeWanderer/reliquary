pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: box
    required property var host
    function find() {
        if (picker.visible) picker.find()
        else if (field.enabled) { field.forceActiveFocus(); field.selectAll() }
    }
    function filter() { previous=0; grip.home(); host.panel.search(field.text,mode.currentIndex) }
    Recess {
        enabled: !!box.host.session.connected; opacity: enabled?1:0.65
        width: parent.width-mode.width-12; height: 39; radius: 9
        depth: 5; liningColor: "#202127"
        Rectangle {
            visible: field.activeFocus; anchors.fill: parent; radius: parent.radius
            color: "transparent"; border.color: "#c0a9f6"
        }
        Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; symbol: "search"; ink: "#bfbfcd"; width: 18 }
        TextField {
            id: field
            objectName: "search"; x: 32; width: parent.width-79; height: parent.height
            placeholderText: "Find a friend"; color: "#f1effb"; placeholderTextColor: "#c0bfca"
            font.pixelSize: 15; background: null; selectByMouse: true
            onTextChanged: if (box.ready) box.filter()
            Keys.onEscapePressed: clear()
            onAccepted: if (list.count>0) box.host.contact(box.host.panel.friends[0])
        }
        Legend {
            anchors.right: parent.right; anchors.rightMargin: 11; anchors.verticalCenter: parent.verticalCenter
            text: list.count; color: "#c1c0cd"; font.family: "monospace"; font.pixelSize: 12
        }
    }
    property bool ready: false
    // A Steam presence update replaces the list. Keep the same part of the
    // directory visible. Explicit searches start at the top in filter().
    property real previous: 0
    Connections {
        target: box.host.panel
        function onRefreshing() { if (list.count) box.previous=grip.offset }
        function onResetDirectory() { mode.currentIndex=0; field.clear(); box.filter() }
        function onRefreshed() {
            Qt.callLater(function() { if (list.count) grip.seek(box.previous) })
        }
    }
    Component.onCompleted: ready=true
    Choice {
        id: mode
        objectName: "filter"
        anchors.right: parent.right; y: 1; width: 121; height: 34
        enabled: !!box.host.session.connected; opacity: enabled?1:0.6
        onEnabledChanged: if (!enabled) popup.close()
        model: ["All","Online","Favorites"]
        onActivated: box.filter()
    }
    Recess {
        y: 48; width: parent.width; height: parent.height-y; radius: 12
        ListView {
            id: list
            objectName: "friends"
            // Keep all four corners of the rectangular clip inside the curved lip.
            anchors.fill: parent; anchors.margins: 4; anchors.leftMargin: 8
            anchors.rightMargin: grip.travel>0?22:8
            clip: true; boundsBehavior: Flickable.StopAtBounds; pixelAligned: false
            model: box.host.panel.friends
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                readonly property var friend: modelData
                readonly property var seat: box.host.people.find(s=>s.id===friend.id)
                readonly property color tone: ["#c4a7ff","#79d8c1","#ffba66","#fd8981","#8cc4ff","#d8e081"][index%6]
                width: ListView.view.width; height: 48
                Rectangle { anchors.fill: parent; radius: 6; color: hover.hovered?"#403f4e":"transparent" }
                HoverHandler { id: hover }
                Rectangle { width: parent.width; height: 1; color: "#17171f"; anchors.bottom: parent.bottom }
                Rectangle { visible: row.index>0; width: parent.width; height: 1; color: "#10ffffff" }
                Rectangle {
                    x: 6; y: 7; width: 34; height: 34; radius: 7
                    color: Qt.rgba(row.tone.r,row.tone.g,row.tone.b,0.15)
                    Grid {
                        id: avatar
                        anchors.centerIn: parent; columns: 7
                        readonly property var patterns: [[28,62,107,127,85,85,34],[65,99,127,93,119,62,28],[34,20,62,107,127,42,65],[28,62,127,73,127,42,99]]
                        Repeater {
                            model: 49
                            Rectangle {
                                required property int index
                                width: 3; height: 3
                                color: avatar.patterns[row.index%4][Math.floor(index/7)]&(1<<(index%7))?row.tone:"transparent"
                            }
                        }
                    }
                }
                Column {
                    x: 51; y: 3; width: star.x-x-4
                    RosterLine {
                        objectName: "rosterName"
                        width: parent.width; text: row.friend.name; color: "#f5f4fc"; font.bold: true
                    }
                    Row {
                        spacing: 6; width: parent.width; height: 18
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 6; height: 6; radius: 3
                            color: ["#a6a4b3","#76cfbb","#abd777","#f4b96c"][row.friend.presence]
                        }
                        RosterLine {
                            objectName: "rosterStatus"
                            width: parent.width-14; height: parent.height; color: "#bcbccc"; font.pixelSize: 12
                            text: ["Offline","Online","In game","Away"][row.friend.presence]+(row.friend.alias?" · "+row.friend.alias:"")
                        }
                    }
                }
                AbstractButton {
                    id: star
                    anchors.right: action.left; anchors.rightMargin: 7; width: 28; height: parent.height
                    hoverEnabled: true
                    opacity: row.friend.starred || hovered || visualFocus ? 1 : 0.32
                    Accessible.name: row.friend.starred?"Remove from favorites":"Add to favorites"
                    contentItem: Item {
                        Glyph {
                            anchors.centerIn: parent; width: 16; height: 16
                            symbol: "star"; ink: row.friend.starred?"#ffcf7d":"#ababba"
                        }
                    }
                    onClicked: box.host.panel.favorite(row.friend.id)
                }
                Key {
                    id: action
                    objectName: "invite"+row.index
                    anchors.right: parent.right; anchors.rightMargin: 8; y: 7
                    width: 86; height: 31
                    face: row.seat?(row.seat.pending?"#eeb869":"#74ceb0"):"#b499ed"
                    ink: "#251e3b"; size: 13
                    enabled: box.host.ready
                    hint: box.host.friendsOnly?"Remote Play invitations are unavailable on this Steam client.":""
                    text: row.seat?(row.seat.pending?"Pending":"Joined"):"Invite"
                    glyph: row.seat?(row.seat.pending?"wait":"pad"):"plus"
                    Accessible.name: text+" "+row.friend.name
                    onClicked: box.host.contact(row.friend)
                }
            }
        }
        ScrollGrip { id: grip; objectName: "friendScroll"; anchors.fill: parent; view: list }
        DirectoryStatus {
            anchors.centerIn: parent; width: parent.width-24
            visible: !list.count
            host: box.host
            filtered: !!field.text || mode.currentIndex!==0
            onClearFilter: { mode.currentIndex=0; field.clear(); box.filter() }
            onPick: picker.open()
        }
    }
    HostGame { id: picker; host: box.host; parent: box.host.contentItem }
}

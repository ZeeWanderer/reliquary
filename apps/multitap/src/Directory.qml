pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Reliquary.Desktop

Item {
    id: box
    required property var host
    readonly property bool picking: picker.showing
    // Keep a native seven-pixel raster. SVG decoders can round the source
    // size at fractional scales and blend neighboring pixels before sampling.
    readonly property var badges: {
        const masks = [
            "..XXX.. .XXXXX. XX.X.XX XXXXXXX X.X.X.X X.X.X.X .X...X.",
            "X.....X XX...XX XXXXXXX X.XXX.X XXX.XXX .XXXXX. ..XXX..",
            ".X...X. ..X.X.. .XXXXX. XX.X.XX XXXXXXX .X.X.X. X.....X",
            "..XXX.. .XXXXX. XXXXXXX X..X..X XXXXXXX .X.X.X. XX...XX"
        ]
        const colors = ["#c4a7ff","#79d8c1","#ffba66","#fd8981","#8cc4ff","#d8e081"]
        const result = []
        for (let i = 0; i < 12; ++i) {
            const ink = colors[i % colors.length]
            const rows = masks[i % masks.length].split(" ")
            const xpm = '/* XPM */\nstatic const char *badge[] = {\n"7 7 2 1",". c None","X c ' +
                        ink + '","' + rows.join('","') + '"};'
            result.push({ink, source: "data:image/x-xpixmap," + encodeURIComponent(xpm)})
        }
        return result
    }
    function find() {
        if (picker.showing) picker.item.find()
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
            onAccepted: if (!box.host.panel.filtering && list.count>0) box.host.contact(box.host.panel.friends[0])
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
        function onInitialFilterLoaded() { mode.currentIndex=box.host.panel.startupFilter }
        function onRefreshing() { if (list.count) box.previous=grip.offset }
        function onResetDirectory() { mode.currentIndex=0; field.clear(); box.filter() }
        function onRefreshed() {
            Qt.callLater(function() { if (list.count) grip.seek(box.previous) })
        }
    }
    Component.onCompleted: {
        mode.currentIndex=host.panel.startupFilter
        ready=true
    }
    Choice {
        id: mode
        objectName: "filter"
        anchors.right: parent.right; y: 1; width: 121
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
                enabled: !box.host.panel.filtering
                required property var modelData
                required property int index
                readonly property var friend: modelData
                readonly property var seat: box.host.people.find(s=>s.id===friend.id)
                readonly property var badge: box.badges[index%box.badges.length]
                readonly property color tone: badge.ink
                width: ListView.view.width; height: 48
                Rectangle { anchors.fill: parent; radius: 6; color: hover.hovered?"#403f4e":"transparent" }
                HoverHandler { id: hover }
                Rectangle { width: parent.width; height: 1; color: "#17171f"; anchors.bottom: parent.bottom }
                Rectangle { visible: row.index>0; width: parent.width; height: 1; color: "#10ffffff" }
                Rectangle {
                    x: 6; y: 7; width: 34; height: 34; radius: 7
                    color: Qt.rgba(row.tone.r,row.tone.g,row.tone.b,0.15)
                    Image {
                        anchors.centerIn: parent
                        objectName: "friendBadge"
                        width: 21; height: 21; smooth: false
                        source: row.badge.source
                    }
                }
                Column {
                    x: 51; y: 3; width: action.x-x-6
                    RosterLine {
                        id: friendName
                        objectName: "rosterName"
                        width: parent.width; text: row.friend.name; color: "#f5f4fc"; font.bold: true
                        HoverHandler { id: nameHover }
                        ToolTip {
                            visible: nameHover.hovered && friendName.truncated
                            delay: 450
                            background: PopupPanel { radius: 7; face: "#292934" }
                            contentItem: Legend {
                                text: row.friend.name; color: "#f5f3fb"; font.pixelSize: 13
                                width: Math.min(implicitWidth, 320); wrapMode: Text.Wrap
                            }
                        }
                    }
                    Row {
                        spacing: 6; width: parent.width-30; height: 18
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
                    enabled: box.host.panel.favoritesAvailable
                    anchors.right: action.left; anchors.rightMargin: 5; width: 28; height: 24; y: 23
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
                    readonly property bool compact: row.width < 350
                    readonly property string label: row.seat?(row.seat.pending?"Pending":"Joined"):"Invite"
                    width: compact?40:86; faceHeight: 31
                    face: row.seat?(row.seat.pending?"#eeb869":"#74ceb0"):"#b499ed"
                    ink: "#251e3b"; size: 13
                    enabled: box.host.ready
                    hint: box.host.friendsOnly?"Remote Play invitations are unavailable on this Steam client.":compact?label+" "+row.friend.name:""
                    text: compact?"":label
                    glyph: row.seat?(row.seat.pending?"wait":"pad"):"plus"
                    Accessible.name: label+" "+row.friend.name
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
            onPick: if (box.host.panel.experimentalHosting) picker.get().open()
        }
    }
    PopupLoader {
        id: picker
        sourceComponent: HostGame { host: box.host; parent: box.host.contentItem }
    }
}

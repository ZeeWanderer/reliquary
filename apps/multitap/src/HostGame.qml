pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel

Popup {
    id: picker
    required property var host
    property var games: []
    property bool loading: false
    property var display: ({ names: [], keys: [], size: "" })
    property string selected: ""
    property string profile: "native"
    readonly property var matches: {
        const term=host.panel.normalized(query.text.trim())
        return term ? games.filter(g=>g.search.includes(term)) : games
    }

    anchors.centerIn: parent
    width: Math.min(host.width-52,380)
    padding: 22
    modal: true; focus: true
    closePolicy: Popup.CloseOnEscape
    Overlay.modal: Rectangle {
        radius: picker.host.framed?Faceplate.CornerRadius:0
        color: "#78080910"; antialiasing: true
    }
    background: PopupPanel { radius: 16; face: "#363743" }

    function find() { query.forceActiveFocus(); query.selectAll() }
    function select(index) {
        const game=matches[index]
        list.currentIndex=index
        if (game && selected===game.id) return
        selected=game?.id || ""
        mouse.checked=!!game && game.profile!=="ordinary"
        profile=game && display.keys.includes(game.profile)?game.profile:"native"
    }
    function change(index) {
        if (!matches.length) return
        select(Math.min(matches.length-1,Math.max(0,index)))
        list.positionViewAtIndex(list.currentIndex,ListView.Contain)
    }
    function refreshDisplay() {
        display=host.panel.display()
        if (!display.keys.includes(profile)) profile="native"
    }
    onMatchesChanged: {
        if (!visible) return
        select(matches.length?0:-1)
        grip.home()
    }
    onAboutToShow: {
        loading=true
        games=[]
        selected=""
        query.clear()
        refreshDisplay()
        select(-1)
        host.panel.discover()
    }
    onOpened: find()
    onClosed: { mode.popup.close(); games=[]; selected="" }
    Connections {
        target: picker.host.panel
        function onChanged() {
            if (picker.visible && !picker.host.session.closed) picker.close()
        }
        function onDiscovered(games, recent) {
            if (!picker.visible) return
            picker.loading=false
            picker.games=games
            const index=picker.matches.findIndex(g=>g.id===recent)
            picker.change(Math.max(0,index))
            if (index>0) Qt.callLater(function() { list.positionViewAtIndex(index,ListView.Contain) })
        }
    }
    Connections {
        target: picker.host
        function onScreenChanged() { if (picker.visible) picker.refreshDisplay() }
    }
    Connections {
        target: picker.host.screen
        function onWidthChanged() { if (picker.visible) picker.refreshDisplay() }
        function onHeightChanged() { if (picker.visible) picker.refreshDisplay() }
    }
    contentItem: Column {
        spacing: 14
        Legend { text: "Host a game · Experimental"; font.pixelSize: 21; font.bold: true; color: "#f5f3ff" }
        Legend {
            width: parent.width; wrapMode: Text.WordWrap; color: "#ffcc99"; font.pixelSize: 14
            text: "Use at your own risk. Gamescope can cause display glitches. Steam may download large caches."
        }
        Recess {
            width: parent.width; height: 39; radius: 9; depth: 5; liningColor: "#202127"
            Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; symbol: "search"; ink: "#bfbfcd"; width: 18 }
            TextField {
                id: query
                objectName: "gameSearch"; x: 35; width: parent.width-86; height: parent.height
                placeholderText: "Find a game"; color: "#f1effb"; placeholderTextColor: "#c0bfca"
                font.pixelSize: 15; background: null; selectByMouse: true
                Keys.onDownPressed: picker.change(list.currentIndex+1)
                Keys.onUpPressed: picker.change(list.currentIndex-1)
                onAccepted: if (launch.enabled) launch.forceActiveFocus()
            }
            Legend {
                anchors.right: parent.right; anchors.rightMargin: 11; anchors.verticalCenter: parent.verticalCenter
                text: list.count; color: "#c1c0cd"; font.family: "monospace"; font.pixelSize: 12
            }
        }
        Recess {
            width: parent.width; height: Math.min(215,Math.max(92,picker.host.height-385)); radius: 12
            ListView {
                id: list
                objectName: "games"
                anchors.fill: parent; anchors.margins: 5; anchors.rightMargin: grip.travel>0?22:5
                clip: true; boundsBehavior: Flickable.StopAtBounds
                model: picker.matches
                keyNavigationEnabled: false
                delegate: AbstractButton {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool chosen: picker.selected===modelData.id
                    objectName: "game"+index
                    width: ListView.view.width; height: 41
                    text: modelData.name
                    hoverEnabled: true
                    activeFocusOnTab: false
                    Accessible.name: text
                    Accessible.selected: chosen
                    onClicked: picker.select(index)
                    background: Rectangle {
                        radius: 7; color: row.chosen?"#4e4662":row.hovered?"#403f4e":"transparent"
                        border.color: row.visualFocus?"#ffebbc":row.chosen?"#a991d5":"#1d1d25"
                    }
                    contentItem: Item {
                        Glyph {
                            symbol: "pad"; x: 10; anchors.verticalCenter: parent.verticalCenter
                            ink: ["#c4a7ff","#79d8c1","#ffba66","#fd8981","#8cc4ff"][row.index%5]
                        }
                        Legend {
                            x: 41; width: parent.width-72; anchors.verticalCenter: parent.verticalCenter
                            text: row.text; elide: Text.ElideRight; font.bold: true; color: "#eceaf6"
                        }
                        Glyph {
                            visible: row.chosen; symbol: "check"; ink: "#d2baff"; width: 16
                            anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }
            ScrollGrip { id: grip; anchors.fill: parent; view: list }
            Legend {
                anchors.centerIn: parent; width: parent.width-28; horizontalAlignment: Text.AlignHCenter
                visible: !list.count; wrapMode: Text.WordWrap; color: "#dedde9"
                text: picker.loading?"Finding installed games…":picker.games.length?
                      "No matching games":"No installed games found. Open Steam to check your library."
            }
        }
        AbstractButton {
            id: mouse
            objectName: "mouseFix"
            width: parent.width; height: 38
            text: "Guest mouse fix"; checkable: true; enabled: !!picker.selected
            opacity: enabled?1:0.5
            Accessible.role: Accessible.CheckBox
            contentItem: Item {
                Column {
                    spacing: 3
                    Legend { text: mouse.text; color: "#ebe9f7"; font.bold: true }
                    Legend {
                        text: mouse.checked?"Start Steam inside Gamescope":"Leave off for gamepads"
                        color: "#cdcbd9"; font.pixelSize: 13
                    }
                }
                Rectangle {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 44; height: 22; radius: 11
                    color: mouse.checked?"#8a71bc":"#202129"
                    border.color: mouse.visualFocus?"#fff2bc":"#16161e"
                    Rectangle {
                        x: mouse.checked?24:3; y: 2; width: 17; height: 17; radius: 9
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#fdfcff" }
                            GradientStop { position: 1; color: "#afadbf" }
                        }
                    }
                }
            }
        }
        Item {
            width: parent.width; height: 39; visible: mouse.checked
            Column {
                spacing: 3
                Legend { text: "Fullscreen"; color: "#ebe9f7"; font.bold: true }
                Legend { text: picker.display.size; color: "#cdcbd9"; font.pixelSize: 13 }
            }
            Choice {
                id: mode
                objectName: "profile"; openAbove: true
                anchors.right: parent.right; y: 2; width: 166; height: 34
                model: picker.display.names
                currentIndex: picker.display.keys.indexOf(picker.profile)
                onActivated: index => picker.profile=picker.display.keys[index]
            }
        }
        Item {
            width: parent.width; height: 35
            Key { objectName: "cancelLaunch"; width: 86; text: "Cancel"; onClicked: picker.close() }
            Key {
                id: launch
                objectName: "launch"
                enabled: !!picker.selected && !!picker.host.session.closed && (!mouse.checked || mode.currentIndex>=0)
                anchors.right: parent.right; width: 86; text: "Launch"; face: "#b499ed"; ink: "#251e3b"
                onClicked: picker.host.panel.launch(picker.selected,mouse.checked?picker.profile:"ordinary")
            }
        }
    }
}

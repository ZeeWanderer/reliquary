pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

Item {
    id: pocket
    readonly property var marksFinish: Window.window?.marksFinish ?? Materials.builtin("classic").marks
    readonly property var paperFinish: Window.window?.paperFinish ?? Materials.builtin("classic").paper
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    readonly property var stockFinish: Window.window?.stockFinish ?? Materials.builtin("classic").stock
    required property var modelData
    readonly property var book: modelData
    required property var trayList
    readonly property var stock: pocket.stockFinish.folders[book.stock]
    readonly property var matches: book.matches
    readonly property bool revealed: (!!book.member && book.active) || (!!book.term && matches.length>0 && matches.length<book.size)
    readonly property bool selected: book.active && !book.member
    readonly property int head: 94
    readonly property int rowHeight: heightHint > 575 ? 47 : 41
    readonly property real heightHint: trayList?.height || 0
    visible: book.listed
    height: visible ? head + (revealed ? matches.length*rowHeight+8 : 0) : 0
    clip: true
    // Relayout of a ListView header pins the old first card. Anchor the
    // folder instead, and keep the opened film in view on small screens.
    function revealSelection() {
        const list = trayList
        if (!list || !visible || !book.active) return
        parent.forceLayout()
        list.forceLayout()
        if (!book.member) {
            const top=parent.y+y
            if (top<list.contentY || top+head>list.contentY+list.height) list.contentY=top
            return
        }
        const index = matches.indexOf(book.member)
        if (revealed && index>=0) {
            const bottom = head+(index+1)*rowHeight+6
            list.positionViewAtBeginning()
            list.contentY += y + Math.max(0,bottom-list.height)
        }
    }
    onHeightChanged: Qt.callLater(revealSelection)
    Connections {
        target: pocket.parent
        function onHeightChanged() { if(pocket.book.active) Qt.callLater(pocket.revealSelection) }
    }
    onSelectedChanged: if(selected)Qt.callLater(revealSelection)
    Connections {
        target: pocket.book
        function onOrderChanged() { if(pocket.revealed) Qt.callLater(pocket.revealSelection) }
        function onMemberChanged() { Qt.callLater(pocket.revealSelection) }
    }
    Rectangle {
        x: 1; y: 15; width: parent.width-2; height: parent.height-y-3; radius: 4
        color: pocket.stock.edge; border.color:pocket.stock.trim
        Image { anchors.fill: parent; opacity: pocket.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
    }
    Repeater {
        model: 3
        Rectangle {
            required property int index
            x: 23+index*6; width: pocket.width-x-25+index*6; height: 41
            y: 5+index*5; color: [pocket.paperFinish.back,pocket.paperFinish.middle,pocket.paperFinish.front][index]; border.color: "#937851"; radius: 5
            Rectangle { x: 80; height: 21; width: 1; color: "#7aa34b35" }
            Rectangle { anchors.right: parent.right; anchors.rightMargin: 18; y: 2; width: 63; height: 3; color: "#a44e33" }
            Image { anchors.fill: parent; opacity: pocket.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
        }
    }
    Column {
        visible: pocket.revealed
        x: 13; y: pocket.head-4; width: parent.width-25
        Repeater {
            model: pocket.revealed ? pocket.matches : []
            delegate: AbstractButton {
                id: child
                required property string modelData
                required property int index
                readonly property var film: pocket.book.cards[modelData] || ({})
                readonly property bool selected: pocket.book.member===modelData && pocket.book.active
                objectName: "chapter"+modelData
                width: parent.width; height: pocket.rowHeight
                hoverEnabled: true
                text: film.title || ""; Accessible.name: text
                onClicked: pocket.book.inspect(modelData)
                background: Rectangle {
                    color: child.selected ? pocket.paperFinish.memberPicked : child.hovered ? pocket.paperFinish.memberHover : pocket.paperFinish.member
                    border.color: "#a68a5c"; radius: 2
                    Image { anchors.fill: parent; opacity: pocket.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                    Rectangle { x: 1; width: child.selected ? 6 : 3; height: parent.height; color: pocket.printingFinish.alert }
                    Rectangle { x: 67; width: 1; height: parent.height; color: pocket.marksFinish.memberLeft }
                    Rectangle { x: 70; width: 1; height: parent.height; color: pocket.marksFinish.memberRight }
                    Rectangle { x: 77; width: parent.width-x-10; height: 1; y: parent.height-6; color: pocket.marksFinish.member }
                }
                contentItem: Item {
                    Ink { x: 12; width: 50; height: parent.height; caps: true; font.pixelSize: 11; color: pocket.printingFinish.number
                          horizontalAlignment: Text.AlignHCenter; text: String(pocket.book.ids.indexOf(child.modelData)+1).padStart(2,"0") }
                    Ink { x: 83; width: parent.width-x-129; height: parent.height; text: child.film.title
                          serif: true; font.pixelSize: 18; font.bold: true }
                    Ink { anchors.right: parent.right; anchors.rightMargin: 48; height: parent.height
                          text: child.film.label || ""
                          color: pocket.printingFinish.progress; font.pixelSize: 13 }
                    PaperCheck {
                        visible: !child.film.unavailable
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        checked: pocket.book.watched.includes(child.modelData)
                        enabled: !pocket.book.drawer.busy && !pocket.book.manager.ui.protects(child.modelData)
                        Accessible.name: "Watched "+child.film.title
                        onClicked: pocket.book.toggle(child.modelData)
                    }
                }
            }
        }
    }
    AbstractButton {
        id: cover
        width: parent.width; height: pocket.head-4
        hoverEnabled: true; Accessible.name: "Folder, "+pocket.book.title
        objectName: "pocket"
        onClicked: pocket.book.cover()
        background: Item {
            Rectangle {
                x: 1; y: 1; width: 149; height: 37; radius: 6
                color: pocket.stock.top; border.color: pocket.stock.trim
            }
            Rectangle { x: 133; y: 2; width: 22; height: 37; rotation: -34; color: pocket.stock.top; radius: 4 }
            Rectangle {
                id: face; y: 21; width: parent.width; height: parent.height-y; radius: 4
                border.color: pocket.stock.trim
                gradient: Gradient {
                    GradientStop { position: 0; color:Qt.lighter(pocket.stock.top,1.08) }
                    GradientStop { position: .04; color: pocket.stock.top }
                    GradientStop { position: .83; color: cover.hovered ? Qt.lighter(pocket.stock.face,1.055) : pocket.stock.face }
                    GradientStop { position: 1; color:pocket.stock.edge }
                }
                Rectangle { x: 2; y: 0; width: 152; height: 6; color: pocket.stock.top }
                Repeater {
                    model: 2
                    Rectangle { required property int index; x: 6; width: face.width-12; height: 1; y: face.height-5-index*3
                        color:Qt.alpha(pocket.stock.trim,0.6)
                        Rectangle { y: 1; width: parent.width; height: 1; color:"#61ffffff" } }
                }
                Image { anchors.fill: parent; opacity: pocket.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
            }
        }
        contentItem: Item {
            Ink { x: 14; y: 2; height: 21; text: "Anime   /   Folder"; caps: true; color: pocket.stock.ink; font.pixelSize: 11 }
            Rectangle {
                x: 15; y: 29; width: parent.width-165; height: 48; color: pocket.paperFinish.folderLabel; radius: 2; border.color:pocket.stock.trim
                Image { anchors.fill: parent; opacity: pocket.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                Rectangle { x: 1; y: 1; height: parent.height-2; width: 5; color: pocket.printingFinish.alert }
                Ink {
                    x: 16; y: 2; height: 25; width: parent.width-x-8
                    text: pocket.book.title; font.pixelSize: pocket.width>600?22:19; serif: true; font.bold: true
                }
                Ink {
                    x: 16; y: 26; height: 18; width: parent.width-x-8; font.pixelSize: 13; color: pocket.printingFinish.folderNote
                    text: pocket.book.next ? "Next   ·   "+(pocket.book.cards[pocket.book.next]?.title || "") : pocket.book.done===pocket.book.size ? "Completed" : "No available cards"
                }
            }
            Column {
                anchors.right: parent.right; anchors.rightMargin: 46; y: 35; spacing: 7
                Ink { anchors.horizontalCenter: parent.horizontalCenter; text: pocket.book.done+" / "+pocket.book.size; mono: true
                      font.bold: true; font.pixelSize: 17; color: pocket.stockFinish.counter }
                Row { spacing: 3
                    Repeater { model: Math.min(12,pocket.book.size)
                        Rectangle { required property int index; width:Math.min(10,Math.floor(86/Math.min(12,pocket.book.size))-3); height: 5; radius: 1
                            color:(pocket.book.size>12 ? index<Math.round(12*pocket.book.done/pocket.book.size) : pocket.book.watched.includes(pocket.book.ids[index])) ? "#29564e" : Qt.alpha(pocket.stock.ink,.34) } }
                }
            }
        }
    }
    AbstractButton {
        width: 38; height: 49; x: parent.width-41; y: 29; hoverEnabled: true
        visible: pocket.matches.length>0
        objectName: "expandFolder"; Accessible.name: pocket.revealed ? "Close folder" : "Show cards in tray"
        onClicked: pocket.revealed ? pocket.book.cover() : pocket.book.inspect(pocket.matches.includes(pocket.book.next) ? pocket.book.next : pocket.matches[0])
        background: Rectangle { color: parent.hovered ? "#18733b17" : "transparent"; radius: 4 }
        InkMark { anchors.centerIn: parent; symbol: "chevron"; rotation: pocket.revealed?90:0; width: 22; ink: "#614826" }
    }
}

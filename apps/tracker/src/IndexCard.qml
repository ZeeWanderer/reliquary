pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

FocusScope {
    id: board
    required property var ui
    property bool preview: false
    readonly property var drawer: ui.drawer
    // Read the selection and populate the fields together. Keep this
    // snapshot (including its revision) until the draft has finished.
    property var card: ({})
    readonly property bool hasCard: !!card.id
    readonly property bool editing: form.editing || partsEditor.opened
    readonly property bool modified: form.modified || partsEditor.modified
    readonly property string draftId: editing && !form.creating ? card.id || "" : ""
    onEditingChanged: if (!editing) showCard()
    Item { id: paperFocus }
    function focusPaper() { paperFocus.forceActiveFocus() }
    property string displayedId: ""
    function showCard() {
        card = drawer.current
        const id = card.id || ""
        form.load()
        if (id !== displayedId) home()
        displayedId = id
    }
    function edit(isNew,kind) { if (!editing && !preview) form.begin(isNew,kind) }
    function parts() { if (!editing && !preview) partsEditor.start() }
    function home() { detailScroll.home() }
    readonly property bool atTop: detailScroll.offset <= 0
    function cancel() {
        if (partsEditor.opened) partsEditor.close()
        else form.finish()
    }
    function save() {
        if (partsEditor.opened) partsEditor.save()
        else form.save()
    }
    function reveal(field) {
        const cursor = field.cursorRectangle
        const top = field.mapToItem(scroll.contentItem,0,cursor.y).y
        const bottom = top + cursor.height
        if (top < detailScroll.offset) detailScroll.seek(top-12)
        else if (bottom > detailScroll.offset+scroll.height) detailScroll.seek(bottom-scroll.height+12)
    }
    Connections {
        target: board.drawer
        function onSelectionChanged() {
            if (!board.editing) board.showCard()
            else if (!board.modified) board.cancel()
        }
    }
    Component.onCompleted: showCard()
    readonly property int overhang: detailScroll.overhang
    readonly property real paperWidth: width - overhang
    readonly property int inset: paperWidth > 430 ? 39 : 28
    readonly property int rightInset: 24
    readonly property color pen: "#245671"

    Rectangle { x: 3; y: 30; width: board.paperWidth+2; height: parent.height-24; color: "#540f0902"; radius: 5 }
    Rectangle { x: 1; y: 24; width: board.paperWidth; height: parent.height-22; color: "#d4bf93"; radius: 4; rotation: -0.9 }
    Rectangle { x: 0; y: 25; width: board.paperWidth; height: parent.height-24; color: "#e6d4b2"; radius: 4; rotation: 0.6 }
    Item {
        id: sheet
        y: 20; width: parent.width; height: parent.height-24
        Rectangle {
            objectName: "paperSheet"
            width: board.paperWidth; height: parent.height
            radius: 4; color: "#fbf1d7"; border.color: "#cfb88c"
            Image { anchors.fill: parent; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
            Rectangle { x: board.inset-16; height: parent.height; width: 1; color: "#54b7473a" }
            Rectangle { x: board.inset-13; height: parent.height; width: 1; color: "#43b7473a" }
            Rectangle { y: 70; height: 2; width: parent.width; color: "#99ab4733" }
            Rectangle { y: 74; height: 1; width: parent.width; color: "#77ab4733" }
        }
        RowLayout {
            x: board.inset; width: board.paperWidth-x-board.rightInset; y: 34
            AbstractButton {
                objectName: "cardType"
                enabled: form.creating
                implicitWidth: kindLabel.implicitWidth+6; implicitHeight: 28
                text: board.hasCard || form.creating ? form.kind : "Index"
                contentItem: Ink {
                    id: kindLabel
                    text: (board.hasCard || form.creating ? form.kind : "Index") + (form.creating ? " ▾" : "")
                    caps: true; font.pixelSize: 13; color: board.ui.tint(form.kind)
                }
                onClicked: types.toggle()
                PaperMenu {
                    id: types; objectName: "cardTypes"; width: 158; y: parent.height
                    Repeater {
                        model: ["novel","manga","anime","series","movie"]
                        PaperItem {
                            required property string modelData
                            text: modelData.charAt(0).toUpperCase()+modelData.slice(1)
                            marked: form.kind === modelData
                            onTriggered: form.chooseType(modelData)
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            Ink { mono: true; font.pixelSize: 13; color: "#8a6245"
                text: partsEditor.opened ? "PARTS" : form.creating ? "NEW" : form.editing ? "DRAFT" : board.card.archived ? "ARCHIVED" :
                      board.ui.demo ? "SAMPLE" : board.hasCard ? "№ "+board.card.id.substring(0,6).toUpperCase() : "" }
        }

        Item {
            id: page
            anchors { top: parent.top; topMargin: 79; left: parent.left; right: parent.right; bottom: feedback.visible ? feedback.top : actions.top; bottomMargin: 8 }
            visible: board.hasCard || form.creating
            ScrollPane {
                id: detailScroll
                objectName: "detailScroll"
                paperInset: board.rightInset
                view: scroll; anchors.fill: parent; visible: !partsEditor.opened
                Flickable {
                    id: scroll
                    anchors.fill: parent; pixelAligned: false; flickableDirection: Flickable.VerticalFlick
                    clip: true; contentHeight: form.height+30; boundsBehavior: Flickable.StopAtBounds
                    onContentHeightChanged: {
                        const field = board.ui.activeFocusItem
                        if (form.editing && board.activeFocus && field && field.cursorRectangle !== undefined) form.reveal(field)
                    }
                    CardEditor { id: form; paper: board; x: board.inset; width: parent.width-x; y: 13 }
                }
            }
            PartsEditor {
                id: partsEditor; ui: board.ui; card: board.card
                paperInset: board.rightInset
                onOpenedChanged: if (!opened) board.home()
                anchors.fill: parent; anchors.leftMargin: board.inset
            }
        }
        Ink {
            id: feedback; objectName: "draftError"
            anchors { bottom: actions.top; bottomMargin: 10; left: actions.left; right: actions.right }
            visible: text.length > 0
            text: form.errorMessage
            color: "#963c29"; font.bold: true; font.pixelSize: 14; wrapMode: Text.Wrap
        }
        RowLayout {
            id: actions; visible: board.hasCard || form.creating
            anchors { bottom: parent.bottom; bottomMargin: 19; left: parent.left; leftMargin: board.inset; right: parent.right; rightMargin: 25+board.overhang }
            Item { Layout.fillWidth: true }
            ActionKey {
                text: board.editing ? "Cancel" : board.card.archived ? "Restore" : "Archive"
                visible: board.editing || board.preview || !board.card.archived
                enabled: !board.drawer.busy; flatInk: true; size: 13
                onClicked: {
                    if (board.editing) board.cancel()
                    else if (board.ui.acceptAction(this,board.card.id)) board.drawer.edit({archived:!board.card.archived},false)
                }
            }
            ActionKey {
                text: board.preview ? "Back to draft" : board.editing ? (partsEditor.opened ? "Save parts" : "Save card") : board.card.archived ? "Restore" : "Edit card"
                enabled: !board.drawer.busy
                dark: true; implicitWidth: board.preview ? 128 : 110; implicitHeight: 37
                onClicked: {
                    if (board.preview) board.ui.returnToDraft()
                    else if (board.editing) board.save()
                    else if (!board.card.archived) board.edit(false,"")
                    else if (board.ui.acceptAction(this,board.card.id)) board.drawer.edit({archived:false},false)
                }
            }
        }
        Ink {
            visible: !board.hasCard && !form.creating; anchors.centerIn: parent; anchors.horizontalCenterOffset: -board.overhang/2; text: "Select a card to inspect it."
            font.pixelSize: 19; serif: true; color: "#766344"
        }
    }

    // Steel spring clip and folded brass lip.
    Item {
        x: (board.paperWidth-width)/2; width: 115; height: 59
        Rectangle { x: 2; y: 6; width: 113; height: 51; radius: 6; color: "#65301e12" }
        Rectangle {
            x: 22; y: 0; width: 71; height: 26; radius: 8; border.color: "#45290d"
            gradient: Gradient {
                GradientStop { position: 0; color: "#fff0b1" }
                GradientStop { position: 0.21; color: "#c89955" }
                GradientStop { position: 1; color: "#5a3b19" }
            }
        }
        Rectangle {
            y: 10; width: parent.width; height: 42; radius: 5; border.color: "#52381d"
            gradient: Gradient {
                GradientStop { position: 0; color: "#aa793c" }
                GradientStop { position: 0.08; color: "#fff0c4" }
                GradientStop { position: 0.3; color: "#e8c588" }
                GradientStop { position: 0.64; color: "#bc8d4a" }
                GradientStop { position: 0.85; color: "#855623" }
                GradientStop { position: 0.92; color: "#fff2b2" }
                GradientStop { position: 1; color: "#755129" }
            }
            Image { anchors.fill: parent; source: "qrc:/materials/steel.png"; fillMode: Image.Tile }
            Repeater {
                model: 3
                Rectangle { required property int index; x: 21; y: 12+index*5; width: parent.width-42; height: 2; color: "#85542d"; radius: 1
                    Rectangle { width: parent.width; y: 2; height: 1; color: "#f6da9f" }
                }
            }
        }
    }

}

pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: sheet
    enabled: !arranging || !book.drawer.busy
    readonly property var marksFinish: Window.window?.marksFinish ?? Materials.builtin("classic").marks
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    readonly property var stockFinish: Window.window?.stockFinish ?? Materials.builtin("classic").stock
    required property var book
    required property int inset
    required property int endMargin
    readonly property color pen: sheet.printingFinish.heading
    readonly property color red: sheet.printingFinish.alert
    readonly property bool small: width < 440
    readonly property int usable: width-inset-endMargin
    readonly property int rowSize: Math.max(39,Math.min(59,Math.floor(ledger.height/Math.max(1,book.size))))
    readonly property bool arranging: book.arranging

    RowLayout {
        x: sheet.inset; y: 32; height: 32; width: sheet.usable
        Ink { caps: true; font.pixelSize: 13; color: sheet.red; text: "Anime   /   Folder" }
        Item { Layout.fillWidth:true }
        AbstractButton {
            visible: !sheet.arranging; implicitWidth:42; implicitHeight:32
            enabled: !sheet.book.drawer.busy
            objectName:"changeStock"; Accessible.name:"Folder color"
            onClicked: stockMenu.toggle()
            background: Item {
                Rectangle { x:1; y:6; width:13; height:8; radius:2; color:sheet.stockFinish.folders[sheet.book.stock].top; border.color:sheet.stockFinish.folders[sheet.book.stock].trim }
                Rectangle { x:1; y:10; width:24; height:15; radius:2; color:sheet.stockFinish.folders[sheet.book.stock].face; border.color:sheet.stockFinish.folders[sheet.book.stock].trim }
                Ink { x:29; height:parent.height; text:"▾"; color:sheet.printingFinish.annotation }
            }
            PaperMenu {
                id:stockMenu; y:parent.height; x:parent.width-width; width:162
                Repeater {
                    model:sheet.stockFinish.folders.length
                    PaperItem {
                        readonly property var modelData: sheet.stockFinish.folders[index]
                        required property int index
                        objectName:"use"+modelData.name
                        text:modelData.name; marked:sheet.book.stock===index
                        onTriggered:sheet.book.update({stock:modelData.name})
                        Rectangle { width:23; height:16; anchors.right:parent.right; anchors.rightMargin:14; anchors.verticalCenter:parent.verticalCenter; radius:2
                              color:parent.modelData.face; border.color:parent.modelData.trim }
                    }
                }
            }
        }
        Ink { mono: true; font.pixelSize: 13; color: sheet.printingFinish.annotation
              text: sheet.arranging ? "ARRANGE" : sheet.book.size+" CARDS" }
    }
    Column {
        id: heading
        x: inset; y: 88; width: sheet.usable; spacing: 6
        Ink { text: sheet.book.title; width: parent.width; serif:true; font.bold:true; font.pixelSize:sheet.small?24:27 }
        RowLayout {
            width: parent.width; height: 34; spacing: 1; visible: !sheet.arranging
            enabled: !sheet.book.drawer.busy
            Ink { caps:true; text: "Order"; color:sheet.printingFinish.annotation; Layout.rightMargin: 7 }
            PaperAction {
                objectName:"chooseOrder"; Layout.minimumWidth:0; Layout.maximumWidth:155
                text: sheet.book.orders[sheet.book.order].name+"  ▾"
                onClicked: orders.toggle()
                PaperMenu {
                    id: orders; y:parent.height; width:218
                    Repeater {
                        model: sheet.book.orders
                        PaperItem {
                            required property int index
                            required property var modelData
                            objectName:"order"+index
                            text:modelData.name; marked:sheet.book.order===index
                            onTriggered: { sheet.book.update({order:index}); ledger.home() }
                        }
                    }
                }
            }
            Item { Layout.fillWidth:true }
            PaperAction {
                visible:sheet.book.order>0; text:"Edit"; objectName:"editOrder"
                hint:"Edit watch order"; treatment:PaperAction.Label
                onClicked:sheet.newOrder(true)
            }
            PaperAction {
                objectName: "newOrder"; size: 13; implicitHeight: 28
                text: "+  Order"; hint: "Start from the current order"; onClicked: sheet.newOrder(false)
            }
        }
        RowLayout {
            width: parent.width; height: 34; spacing: 8; visible: sheet.arranging
            Ink { text: "Order name"; caps:true; color:sheet.printingFinish.annotation }
            PaperField {
                id: orderTitle; Layout.fillWidth: true; text: sheet.book.name
                maximumLength: 30; placeholderText: "Name this order"
                onTextEdited: sheet.book.name=text
                onAccepted: if (sheet.book.validName) sheet.book.save()
            }
        }
        RowLayout {
            width: parent.width; height: 24
            Ink { text: sheet.arranging ? "Position" : "Watched"; caps: true; color:sheet.printingFinish.annotation; font.pixelSize: 10 }
            Item { Layout.fillWidth:true }
            Ink { caps: true; font.pixelSize: 10; color:sheet.printingFinish.annotation
                text: sheet.arranging ? "Move" : "Progress" }
        }
    }
    function newOrder(edit) {
        book.arrange(edit)
        orderTitle.text=book.name
        orderTitle.forceActiveFocus()
        orderTitle.selectAll()
        ledger.home()
    }
    ScrollPane {
        id: ledger
        frame: ScrollPane.Ledger; paperInset: sheet.endMargin-overhang; view: list
        anchors {top:heading.bottom; topMargin:3; left:parent.left; leftMargin:sheet.inset; right:parent.right
                 bottom:parent.bottom; bottomMargin:85 }
        ListView {
            id: list; anchors.fill: parent; clip:true
            boundsBehavior: Flickable.StopAtBounds; pixelAligned:false
            model: sheet.arranging ? sheet.book.draft : sheet.book.ids
            delegate: Item {
                id: row
                required property int index
                required property string modelData
                readonly property bool isNext: !sheet.arranging && sheet.book.next===modelData
                readonly property var info: sheet.book.cards[modelData] || ({})
                width: list.width; height: sheet.rowSize
                Rectangle { anchors.fill:parent; color: row.isNext?sheet.marksFinish.highlight:readingKey.hovered?sheet.marksFinish.ledgerHover:"transparent" }
                Rectangle { width:parent.width; height:1; y:parent.height-1; color:"#68849b99" }
                Rectangle { visible: row.isNext; y:4; height:parent.height-8; width:3; color:sheet.printingFinish.alert }
                Ink { x:1; width:31; height:parent.height; visible:sheet.arranging
                      text:row.index+1; font.bold:true; mono:true; color:sheet.pen; horizontalAlignment:Text.AlignHCenter }
                PaperCheck {
                    enabled: !row.info.unavailable && !sheet.book.drawer.busy && !sheet.book.manager.ui.protects(row.modelData)
                    visible: !sheet.arranging; objectName:"tick"+row.modelData
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    checked: sheet.book.watched.includes(row.modelData)
                    Accessible.name: row.info.title+" watched"; onClicked: sheet.book.toggle(row.modelData)
                }
                AbstractButton {
                    id: readingKey; hoverEnabled: true
                    objectName:"openFilm"+row.modelData
                    x: 34; width: parent.width-x-(sheet.arranging?72:0); height: parent.height
                    enabled: !sheet.arranging && !row.info.unavailable
                    text:row.info.title || ""; Accessible.name: text
                    onClicked: sheet.book.inspect(row.modelData)
                    background: Rectangle { color:"transparent"; border.color:readingKey.visualFocus?sheet.printingFinish.annotation:"transparent"; radius:2 }
                    contentItem: RowLayout {
                        spacing:sheet.small?6:8
                        Ink {
                            objectName:"ledgerTitle"+row.index; text:row.info.title || ""; Layout.fillWidth:true; Layout.minimumWidth: 0
                            font.bold:row.isNext || readingKey.hovered; font.pixelSize:sheet.small?16:18; serif:true
                            fontSizeMode:Text.HorizontalFit; minimumPixelSize: 13
                            color: readingKey.hovered ? sheet.printingFinish.positive : row.isNext ? sheet.printingFinish.alert : sheet.printingFinish.ink
                        }
                        Ink { visible: !sheet.arranging; font.pixelSize: sheet.small?12:13
                            text: row.info.unavailable ? "Unavailable" : row.info.label || ""
                            color: row.isNext ? sheet.printingFinish.alert : sheet.printingFinish.annotation; Layout.rightMargin:4 }
                    }
                }
                Row {
                    visible:sheet.arranging; anchors.right: parent.right
                    anchors.verticalCenter:parent.verticalCenter
                    PaperAction { objectName:"moveUp"+row.modelData; treatment:PaperAction.Label; text:"↑"; hint:"Move up"
                        enabled:row.index>0; onClicked: sheet.shift(row.index,-1) }
                    PaperAction { objectName:"moveDown"+row.modelData; treatment:PaperAction.Label; text:"↓"; hint:"Move down"
                        enabled:row.index+1<sheet.book.size; onClicked: sheet.shift(row.index,1) }
                }
            }
        }
    }
    function shift(i,d) {
        const top = ledger.offset
        book.move(i,d)
        list.forceLayout()
        ledger.seek(top)
        list.positionViewAtIndex(i+d,ListView.Contain)
    }
    RowLayout {
        visible: !sheet.arranging
        x: inset; width: sheet.usable; height: 42; y: parent.height-58; spacing: 4
        Ink { text: sheet.book.done+" of "+sheet.book.size+" done"; font.bold:true; font.pixelSize: sheet.small?14:16; color:sheet.pen }
        Item { Layout.fillWidth:true }
        PaperAction { text:"Edit folder"; objectName:"editFolder"; size:13
                      treatment:PaperAction.Label; onClicked:sheet.book.manager.begin(null,sheet.book) }
        PaperAction { objectName:"openNext"; text:sheet.book.next ? "Open next   ›" : sheet.book.size===sheet.book.done ? "Completed" : "Unavailable"
                      enabled:!!sheet.book.next; treatment:PaperAction.Primary; implicitHeight:36
                      onClicked:sheet.book.inspect(sheet.book.next) }
    }
    RowLayout {
        visible: sheet.arranging
        x: inset; width:sheet.usable; height:42; y:parent.height-58
        PaperAction {
            visible:sheet.book.editing>0 && sheet.book.validName; treatment:PaperAction.Label
            text: "Delete"; hint:"Delete this order"; onClicked:sheet.book.dropOrder()
        }
        Ink { text:sheet.book.validName ? "" : "Use a unique name"; color:sheet.red; Layout.fillWidth:true; Layout.minimumWidth:0; wrapMode:Text.Wrap }
        PaperAction { text:"Cancel"; treatment:PaperAction.Label; onClicked:sheet.book.cancel() }
        PaperAction { text:"Save order"; objectName:"storeOrder"; enabled:sheet.book.validName; treatment: PaperAction.Primary
                      onClicked:sheet.book.save() }
    }
}

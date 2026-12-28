pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Layouts
import QtQuick.Controls.Basic

Item {
    id: form
    enabled: !filing.drawer.busy
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    required property var filing
    required property int inset
    required property int endMargin
    readonly property int usable:width-inset-endMargin
    readonly property color pen:form.printingFinish.handwriting
    readonly property bool small:height<598
    component Legend: Ink { caps:true; font.pixelSize:11; color:form.printingFinish.annotation }
    RowLayout {
        x:form.inset; width:form.usable; y:32; height:32
        Ink { text:"Anime"; caps:true; color:form.printingFinish.alert; font.pixelSize:13 }
        Item { Layout.fillWidth:true }
        Ink { text:form.filing.revising?"EDIT FOLDER":"NEW FOLDER"; mono:true; color:form.printingFinish.annotation; font.pixelSize:13 }
    }
    Column {
        id: head; x:form.inset; y:form.small?83:92; width:form.usable; spacing:form.small?6:10
        Legend {text:"Folder name"}
        PaperField {
            id: title; objectName:"folderTitle"
            width:parent.width; height:35; placeholderText:"Name this folder"
            font.family:"Liberation Serif"; font.pixelSize:25; font.bold:true
            maximumLength:100
            onTextChanged: if(form.filing.picking)form.filing.name=text
            onAccepted: if(form.filing.canSave)form.filing.save()
        }
        Legend {text:"Folder color"}
        StockPicker { width:parent.width; target:form.filing }
        Ink {
            width:parent.width; color:form.printingFinish.annotation; wrapMode:Text.Wrap
            font.pixelSize:13; text:"Click to add or remove cards. Shift-click selects a range."
        }
        RowLayout {
            width:parent.width; height:24
            Legend {text:"Release order"}
            Item { Layout.fillWidth:true }
            Ink {text:form.filing.count+" selected"; font.bold:true; color:form.pen; font.pixelSize:14}
        }
    }
    Component.onCompleted: {
        title.text=form.filing.name
        title.forceActiveFocus()
        title.selectAll()
        rail.home()
    }
    ScrollPane {
        id: rail; frame: ScrollPane.Ledger; view:members; paperInset:form.endMargin-overhang
        anchors {top:head.bottom; topMargin:3; left:parent.left; leftMargin:form.inset; right:parent.right; bottom:parent.bottom; bottomMargin:form.small?80:90}
        ListView {
            id:members; anchors.fill:parent; clip:true
            pixelAligned:false; boundsBehavior:Flickable.StopAtBounds
            model:form.filing.chosen
            delegate: Item {
                id: line
                required property int index
                required property var modelData
                width:members.width; height:form.small?44:54
                Rectangle {width:parent.width; anchors.bottom:parent.bottom; height:1; color:"#65809a97"}
                RowLayout {
                    anchors.fill:parent; spacing:1
                    Ink { text:String(line.index+1).padStart(2,"0"); mono:true; font.pixelSize:14; font.bold:true; color:form.pen; Layout.preferredWidth:30 }
                    Column {
                        Layout.fillWidth:true; Layout.minimumWidth:0; spacing:1
                        Ink { width:parent.width; text:line.modelData.title; font.bold:true; font.pixelSize:form.small?16:18; serif:true }
                        Ink { width:parent.width; text:line.modelData.unavailable ? "Unavailable" : form.filing.ui.stateName(line.modelData.status)+(line.modelData.label?"   ·   "+line.modelData.label:""); color:form.printingFinish.annotation; font.pixelSize:12 }
                    }
                    PaperAction { objectName:"up"+line.index; enabled:line.index>0; text:"↑"; hint:"Move up"; treatment:PaperAction.Label; onClicked:form.shift(line.index,-1) }
                    PaperAction { objectName:"down"+line.index; enabled:line.index+1<form.filing.count; text:"↓"; hint:"Move down"; treatment:PaperAction.Label; onClicked:form.shift(line.index,1) }
                    PaperAction { objectName:"remove"+line.index; text:"×"; hint:"Remove from folder"; treatment:PaperAction.Label; onClicked:form.filing.remove(line.modelData.id) }
                }
            }
        }
        Ink { anchors.centerIn:parent; visible:!form.filing.count; text:"Select cards in the tray"; serif:true; font.pixelSize:19; color:form.printingFinish.annotation }
    }
    function shift(i,d) {
        const top=rail.offset
        filing.move(i,d)
        members.forceLayout(); rail.seek(top); members.positionViewAtIndex(i+d,ListView.Contain)
    }
    property bool confirming: false
    RowLayout {
        visible: form.confirming
        x: inset; width: form.usable; height:42; y:parent.height-58
        Ink { Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:13; text:"Keep cards and discard all orders?" }
        PaperAction { text:"Cancel"; treatment:PaperAction.Label; onClicked:form.confirming=false }
        PaperAction { text:"Ungroup"; objectName:"confirmUngroup"; onClicked:form.filing.dissolve() }
    }
    RowLayout {
        visible: !form.confirming
        PaperAction {
            visible: !!form.filing.revising
            text:"Ungroup"; objectName:"ungroup"; treatment:PaperAction.Label
            onClicked:form.confirming=true
        }
        x:inset; width:form.usable; height:42; y:parent.height-58; spacing:4
        Ink { Layout.fillWidth:true; Layout.minimumWidth:0; wrapMode:Text.Wrap; font.pixelSize:13; color:form.printingFinish.annotation
              text:form.filing.count<2 ? "Select at least two cards" : !form.filing.name.trim()?"Enter a name":"" }
        PaperAction { text:"Cancel"; objectName:"cancelFiling"; treatment:PaperAction.Label; onClicked:form.filing.cancel() }
        PaperAction { text:form.filing.revising?"Save folder":"Create folder"; objectName:"saveFiling"
                      enabled:form.filing.canSave; treatment:PaperAction.Primary; implicitHeight:36; onClicked:form.filing.save() }
    }
}

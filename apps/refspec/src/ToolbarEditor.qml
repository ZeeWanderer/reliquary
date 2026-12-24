pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "Commands.js" as Commands

Column {
    id: toolbar
    required property string order
    required property string hidden
    readonly property var buttons: Commands.toolbar(order).concat([Commands.entries.find(e=>e[0]==="branch")])
    readonly property var excluded: hidden.split(" ").filter(s=>!!s)
    property string selected: Commands.toolbarIds[0]
    readonly property int index: buttons.findIndex(e=>e[0]===selected)
    signal update(string name, string value)
    spacing: 5
    function move(by) {
        const ids=buttons.slice(0,-1).map(e=>e[0])
        ids.splice(index,1)
        ids.splice(index+by,0,selected)
        update("pinned",ids.join(" "))
    }
    Label { text: "Toolbar"; font.weight: Font.Black; color: "#ffbf65"; height: 26 }
    Flow {
        width: parent.width; spacing: 3
        Repeater {
            model: toolbar.buttons
            Key {
                required property var modelData
                symbol: modelData[2]; hint: modelData[1]
                width: 32; height: 32
                lit: toolbar.selected===modelData[0]
                readonly property bool excluded: toolbar.excluded.includes(modelData[0])
                hintDetail: excluded ? "Hidden from the toolbar" : ""
                Rectangle {
                    visible: parent.excluded
                    anchors { right: parent.right; top: parent.top }
                    width: 12; height: 10; radius: 3; color: "#15191c"; border.color: "#949ba2"
                    Rectangle { anchors.centerIn: parent; width: 6; height: 2; color: "#e5e9ee" }
                }
                onClicked: toolbar.selected=modelData[0]
            }
        }
    }
    RowLayout {
        width: parent.width
        Label { Layout.fillWidth: true; text: toolbar.selected==="branch" ? "Create branch · beside checkout" : Commands.label(toolbar.selected); color: "#ffbc63" }
        Key { symbol: "prev"; hint: "Move left"; enabled: toolbar.index>0 && toolbar.selected!=="branch"; onClicked: toolbar.move(-1) }
        Key { symbol: "next"; hint: "Move right"; enabled: toolbar.index+2<toolbar.buttons.length; onClicked: toolbar.move(1) }
        Key {
            readonly property bool hidden: toolbar.excluded.includes(toolbar.selected)
            text: hidden ? "Show" : "Hide"
            onClicked: toolbar.update("hidden",(hidden ? toolbar.excluded.filter(s=>s!==toolbar.selected) :
                                                toolbar.excluded.concat(toolbar.selected)).join(" "))
        }
        Key { text: "Reset"; onClicked: { toolbar.update("pinned",""); toolbar.update("hidden","") } }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls
import QtQuick.Layouts
import "Materials.js" as Materials

Column {
    id: lights
    required property var panel
    spacing: 6
    Label { text: "Indicator lights"; font.weight: Font.Black; color: "#ffbf65"; height: 26 }
    Repeater {
        model: [
            {key:"pullLight",symbol:"pull",name:"Incoming"},
            {key:"pushLight",symbol:"push",name:"Outgoing"},
            {key:"pilotLight",symbol:"filter",name:"Selector"}
        ]
        RowLayout {
            id: row
            required property var modelData
            readonly property string name: modelData.key
            readonly property var previewSkin: lights.panel.preview
            readonly property var signalColor: name==="pullLight" ? previewSkin.incoming :
                                               name==="pushLight" ? previewSkin.outgoing : null
            readonly property string value: lights.panel.values[name] ?? Materials.lightDefaults[name]
            width: lights.width; spacing: 6
            Key {
                objectName: "sample-"+row.name
                symbol: row.modelData.symbol; kind: Key.Command
                lit: row.signalColor ? null : true
                pilotColor: row.previewSkin.pilotLight
                lamp: row.signalColor; illuminated: true
                hint: "Edit "+row.modelData.name.toLowerCase()+" color"
                onClicked: { hex.forceActiveFocus(); hex.selectAll() }
            }
            Label {
                Layout.preferredWidth: 104
                text: (row.signalColor ? row.signalColor.marker+"  " : "")+row.modelData.name
                color: row.signalColor ? row.signalColor.ink : "#dce0e5"
            }
            Grid {
                columns: lights.width<505 ? 4 : 8
                spacing: 3
                Repeater {
                    model: ["#00c0ff","#20d9ac","#a0dc37","#ffc22e","#ff5d02","#ff1d6d","#b476ff","#eeeeef"]
                    Controls.AbstractButton {
                        id: sample
                        required property string modelData
                        readonly property bool selected: row.value.toLowerCase()===modelData
                        width: lights.width<565 ? 18 : 25; height: lights.width<505 ? 20 : 28
                        focusPolicy: Qt.StrongFocus; hoverEnabled: true
                        Accessible.name: row.modelData.name+" "+modelData
                        Accessible.role: Accessible.RadioButton
                        Accessible.checked: selected
                        background: Rectangle {
                            color: "#101417"; radius: 4
                            border.color: sample.visualFocus ? "#fff4c9" : sample.hovered ? "#949ba4" : "#090b0c"
                            Rectangle {
                                anchors.fill: parent; anchors.margins: 4; radius: 2
                                color: sample.modelData
                                Label {
                                    anchors.centerIn: parent; text: "✓"; visible: sample.selected
                                    color: "#15191c"; font.bold: true; font.pixelSize: 13
                                }
                            }
                        }
                        onClicked: lights.panel.change(row.name,modelData)
                    }
                }
            }
            Field {
                id: hex
                objectName: "color-"+row.name
                Accessible.name: row.modelData.name+" hex color"
                search: false; Layout.preferredWidth: 95; Layout.minimumWidth: 84
                text: row.value; color: Materials.validLight(text) ? "#e6e9ec" : "#ff9789"
                onTextEdited: lights.panel.change(row.name,text)
            }
            Item { Layout.fillWidth: true }
            Key {
                objectName: "reset-"+row.name
                text: lights.panel.local ? "Inherit" : "Reset"
                enabled: (lights.panel.local ? lights.panel.overrides : lights.panel.defaults)[row.name]!==undefined
                onClicked: lights.panel.change(row.name,undefined)
            }
        }
    }
}

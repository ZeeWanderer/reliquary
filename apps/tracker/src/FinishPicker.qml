pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "Materials.js" as Materials

// Miniature cabinet with a selected record, pencil and printed action.
// Each sample always shows its own materials, even during live preview.
RowLayout {
    id: strip
    required property var current
    property var custom: null
    signal chosen(var sample)
    spacing: 8
    Repeater {
        model: Materials.names.length + 1
        AbstractButton {
            id: key
            required property int index
            readonly property bool imported: index===Materials.names.length
            readonly property var sample: imported ? strip.custom ?? strip.current : Materials.builtin(Materials.names[index])
            readonly property bool picked: strip.current.source===sample.source
            visible: !imported || !!strip.custom
            text: sample.name
            objectName: imported ? "customFinish" : "finish"+sample.name
            Accessible.name: text
            Accessible.selected: picked
            Accessible.role: Accessible.RadioButton
            hoverEnabled: true
            Layout.preferredWidth: 120
            Layout.minimumWidth: 0
            Layout.fillWidth: true
            Layout.preferredHeight: 65
            onClicked: strip.chosen(sample)
            CardHint { offered: key.hovered && key.imported; text: key.text }
            background: Rectangle {
                radius: 5
                border.width: key.visualFocus || key.picked ? 2 : 1
                border.color: key.visualFocus ? strip.current.marks.focus :
                              key.picked ? strip.current.marks.action : key.sample.metal.outline
                gradient: Gradient {
                    GradientStop { position: 0; color: key.sample.metal.crown }
                    GradientStop { position: 0.35; color: key.sample.metal.enamel }
                    GradientStop { position: 1; color: key.sample.metal.lower }
                }
                Image { anchors.fill: parent; anchors.margins: 3; source:"qrc:/materials/steel.png"; fillMode: Image.Tile }
            }
            contentItem: Item {
                Rectangle {
                    x: 7; y: 6; height: 30; width: parent.width-14; radius: 2
                    color: key.sample.paper.sheet
                    border.color: key.sample.paper.rim
                    Rectangle { x: 1; y: 1; height: 28; width: 8; color: key.sample.paper.picked }
                    Rectangle { x: 10; height: parent.height; width: 1; color: key.sample.marks.rule }
                    Image { anchors.fill: parent; source:"qrc:/materials/paper.png"; fillMode: Image.Tile; opacity:key.sample.paper.grain }
                    Ink {
                        x: 15; height: parent.height; width: parent.width-42
                        text: "S1E4"; mono: true; font.pixelSize: 14; font.bold: true
                        color: key.sample.printing.handwriting
                    }
                    InkMark { symbol: "advance"; width: 18; x: parent.width-23; y: 6; ink: key.sample.marks.action }
                }
                Ink {
                    x: 5; y: 36; height: 25; width: parent.width-10
                    color: key.hovered || key.picked ? "#ffda87" : "#fff1cf"
                    text: (key.picked ? "✓  " : "")+key.text
                    font.pixelSize: 13; font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }
    }
}

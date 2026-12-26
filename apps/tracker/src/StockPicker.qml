pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "Stocks.js" as Stocks

RowLayout {
    id: row
    required property var target
    spacing: 5
    Repeater {
        model:Stocks.paper
        delegate: AbstractButton {
            id: swatch
            required property var modelData
            required property int index
            readonly property bool picked: row.target.stock===index
            Layout.fillWidth:true; Layout.preferredWidth:80; Layout.preferredHeight:49
            objectName:"stock"+modelData.name
            Accessible.name:modelData.name; Accessible.selected:picked
            onClicked:row.target.stock=index
            hoverEnabled:true
            background: Item {
                Rectangle {
                    x:0; y:1; width:parent.width*0.54; height:18; radius:4
                    color:swatch.modelData.top; border.color:swatch.modelData.trim
                }
                Rectangle {
                    anchors.fill:parent; anchors.topMargin:9; radius:3
                    border.color:swatch.modelData.trim
                    gradient: Gradient {
                        GradientStop { position:0; color:swatch.modelData.top }
                        GradientStop { position:0.88; color:swatch.modelData.face }
                        GradientStop { position:1; color:swatch.modelData.edge }
                    }
                    Image { anchors.fill:parent; source:"qrc:/materials/paper.png"; fillMode:Image.Tile }
                    Rectangle { x:1; width:parent.width*0.54-3; height:3; color:swatch.modelData.top }
                    Rectangle { anchors.fill:parent; anchors.margins:3; color:"transparent"; radius:2
                        border.color:swatch.picked?"#26555a":swatch.visualFocus||swatch.hovered?"#876132":"transparent"
                        border.width:swatch.picked?2:1 }
                }
            }
            contentItem: Ink { text:swatch.modelData.name; horizontalAlignment:Text.AlignHCenter; topPadding:8
                font.pixelSize:14; font.bold:true; color:swatch.modelData.ink }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel

// A detented pair. The lamp and depressed cap agree even with no hover.
Item {
    id: pair
    required property bool shared
    required property bool available
    opacity: available ? 1 : 0.68
    signal changeRequested()
    HoverHandler { id: pointer }
    ToolTip {
        visible: pointer.hovered && !pair.available
        delay: 550
        background: PopupPanel { radius: 7; face: "#292934" }
        contentItem: Legend { text: "Set up controller sharing in Settings."; color: "#f5f3fb"; font.pixelSize: 13 }
    }
    Recess { anchors.fill: parent; radius: 10; depth: 3; liningColor: "#16161d" }
    Row {
        x: 4; y: 3; spacing: 3
        Repeater {
            model: ["Separate","Shared"]
            AbstractButton {
                id: part
                required property int index
                required property string modelData
                readonly property bool latched: pair.shared === (index===1)
                objectName: index===0?"separateMode":"sharedMode"
                Accessible.name: modelData+" gamepad mode"
                Accessible.checked: latched
                enabled: pair.available
                hoverEnabled: true
                width: (pair.width-11)/2; height: pair.height-10
                onClicked: if(!latched) pair.changeRequested()
                background: KeyCap {
                    id: cap; control: part; down: part.down; latched: part.latched
                    face: part.latched ? "#474853" : "#595965"; corners:6
                }
                contentItem: Row {
                    leftPadding: 10; spacing: 6
                    Rectangle {
                        width: 9; height: 9; radius: 4.5
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: cap.travel
                        color: part.latched ? (part.index===1?"#a9f4c5":"#e1d0ff") : "#24252c"
                        border.width: 1; border.color: part.latched ? "#ccffffff" : "#22222b"
                    }
                    Legend {
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: cap.travel
                        text: part.modelData; font.pixelSize:14; font.bold:true; color:"#f0effa"
                    }
                }
            }
        }
    }
}

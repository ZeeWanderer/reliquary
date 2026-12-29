pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel

// The detent shows intent. Changing focus or delivery changes only the lamp.
Item {
    id: pair
    required property bool shared
    required property bool delivering
    required property bool interrupted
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
        x: 4; y: 3; spacing: 4
        Repeater {
            model: ["Separate","Shared"]
            AbstractButton {
                id: part
                required property int index
                required property string modelData
                readonly property bool latched: pair.shared === (index===1)
                objectName: index===0?"separateMode":"sharedMode"
                Accessible.name: modelData+" gamepad mode"
                Accessible.role: Accessible.RadioButton
                Accessible.checkable: true
                Accessible.checked: latched
                bottomInset: Faceplate.KeyDrop
                bottomPadding: bottomInset
                enabled: pair.available
                hoverEnabled: true
                width: (pair.width-12)/2; height: pair.height-10+bottomInset
                property bool changing: false
                onPressed: changing = !latched
                onClicked: if (changing && !latched) pair.changeRequested()
                background: KeyCap {
                    id: cap; control: part; down: part.down; latched: part.latched
                    face: part.latched ? "#474853" : "#595965"; corners:6
                }
                contentItem: Item {
                    Row {
                        objectName: "keyLegend"
                        anchors.centerIn: parent; anchors.verticalCenterOffset: cap.travel
                        spacing: 6
                        Rectangle {
                            objectName: "keyLamp"
                            width: 9; height: 9; radius: 4.5
                            anchors.verticalCenter: parent.verticalCenter
                            color: !part.latched ? "#24252c" : part.index===0 ? "#e1d0ff" :
                                   pair.interrupted ? "#ff857d" : pair.delivering ? "#a9f4c5" : "#ffbc69"
                            border.width: 1; border.color: part.latched ? "#ccffffff" : "#22222b"
                        }
                        Legend {
                            text: part.modelData; font.pixelSize:14; font.bold:true; color:"#f0effa"
                        }
                    }
                }
            }
        }
    }
}

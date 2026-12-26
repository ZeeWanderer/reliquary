import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

Button {
    id: key
    readonly property var metalFinish: Window.window?.metalFinish ?? Materials.builtin("classic").metal
    hoverEnabled: true
    property bool legend: false
    property bool marked: false
    property string hint: ""
    property int size: 14
    implicitHeight: 34
    implicitWidth: Math.max(34, caption.implicitWidth + 22)
    padding: 0
    activeFocusOnTab: true
    CardHint { offered: key.hovered && !key.down; text: key.hint }
    Accessible.name: hint || text
    contentItem: Ink {
        id: caption
        horizontalAlignment: Text.AlignHCenter
        text: key.text
        font.pixelSize: key.size
        font.bold: true
        color: key.marked ? "#ffda87" : key.legend ? "#fff1cf" : "#fffaec"
        opacity: key.enabled ? 1 : 0.48
        topPadding: key.down && !key.legend ? 4 : 0
    }
    background: Item {
        Rectangle {
            visible: !key.legend
            x: 0; y: 2; width: parent.width; height: parent.height
            radius: 5; color: "#80081614"
        }
        Rectangle {
            y: key.down ? 2 : 0
            width: parent.width; height: parent.height
            radius: 5
            border.color: key.metalFinish.seat
            gradient: Gradient {
                GradientStop { position: 0; color: key.metalFinish.keyTop }
                GradientStop { position: 0.08; color: key.metalFinish.key }
                GradientStop { position: 1; color: key.metalFinish.keyBottom }
            }
            visible: !key.legend
        }
        Rectangle {
            anchors.fill: parent; radius: 5
            color: key.down ? "#22000000" : key.hovered ? "#21ffffff" : "transparent"
            border.width: key.visualFocus ? 2 : 0; border.color: "#fba04c"
        }
        Rectangle {
            visible: key.marked
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height - 6 + (key.down && !key.legend ? 2 : 0)
            width: Math.min(38,parent.width/2); height: 2; color: "#ffda87"
        }
    }
}

import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

Button {
    id: key
    readonly property var metalFinish: Window.window?.metalFinish ?? Materials.builtin("classic").metal
    hoverEnabled: true
    property bool legend: false
    property bool marked: false
    readonly property int depth: legend ? 0 : 2
    readonly property int lift: down ? 0 : depth
    property string hint: ""
    property int size: 14
    implicitHeight: 34
    implicitWidth: Math.max(34, implicitContentWidth + 22)
    padding: 0
    topPadding: depth - lift
    bottomPadding: lift
    activeFocusOnTab: true
    CardHint { offered: key.hovered && !key.down; text: key.hint }
    Accessible.name: hint || text
    contentItem: Ink {
        horizontalAlignment: Text.AlignHCenter
        text: key.text
        font.pixelSize: key.size
        font.bold: true
        color: key.marked ? "#ffda87" : key.legend ? "#fff1cf" : "#fffaec"
        opacity: key.enabled ? 1 : 0.48
    }
    background: Item {
        Rectangle {
            id: opening
            objectName: "keyOpening"
            visible: !key.legend
            y: key.depth; width: parent.width; height: parent.height - key.depth
            radius: 5; color: "#80081614"
        }
        Rectangle {
            id: face
            objectName: "keyFace"
            y: opening.y - key.lift; width: opening.width; height: opening.height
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
            objectName: "keyShade"
            anchors.fill: face; radius: 5
            color: key.down ? "#22000000" : key.hovered ? "#21ffffff" : "transparent"
        }
        Rectangle {
            visible: key.visualFocus
            anchors.fill: parent; radius: 5; color: "transparent"
            border.width: 2; border.color: "#fba04c"
        }
        Rectangle {
            visible: key.marked
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: face.bottom; anchors.bottomMargin: 4
            width: Math.min(38,parent.width/2); height: 2; color: "#ffda87"
        }
    }
}

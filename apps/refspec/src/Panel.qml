import QtQuick
import "Materials.js" as Materials

Rectangle {
    default property alias contents: body.data
    property alias titleBar: top.data
    readonly property var skin: Window.window?.skin
    property bool headerVisible: true
    property alias inset: body.color
    color: "#1a1d22"
    Rectangle {
        id: top
        visible: parent.headerVisible
        width: parent.width; height: visible ? Materials.panelHeight : 0
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.lighter(top.parent.skin?.Toolbar || "#45464e",1.21) }
            GradientStop { position: 1; color: Qt.darker(top.parent.skin?.Toolbar || "#45464e",1.26) }
        }
        Rectangle { width: 1; height: parent.height; color: "#22ffffff" }
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: "#54000000" }
        Rectangle { width: parent.width; height: 1; color: "#686970" }
        Rectangle { width: parent.width; height: 1; y: parent.height-1; color: "#141518" }
    }
    Rectangle {
        id: body
        anchors { top: top.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
        color: parent.skin?.Window || "#1b1f24"; clip: true
    }
}

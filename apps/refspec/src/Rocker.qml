pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

Controls.AbstractButton {
    id: rocker
    property bool caution: false
    property bool indicatorOnly: false
    checkable: true
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    implicitHeight: 30; implicitWidth: indicatorOnly ? 44 : label.implicitWidth+57
    padding: 0
    background: Rectangle {
        radius: 4
        color: rocker.hovered && rocker.enabled ? "#12f5f1dd" : "transparent"
        border.color: rocker.visualFocus ? "#ffca77" : "transparent"
    }
    contentItem: Item {
        opacity: rocker.enabled ? 1 : 0.6
        Rectangle {
            id: socket
            x: 2; anchors.verticalCenter: parent.verticalCenter
            width: 40; height: 22; radius: 4; color: "#101419"; border.color: "#080b0d"
            readonly property color light: rocker.caution ? "#ff9879" : "#ffbf61"
            Rectangle { x: 2; y: 21; height: 1; width: 36; color: "#525962" }
            // The uncovered end carries a power mark, even without color.
            Rectangle {
                x: rocker.checked ? 8 : 26; y: 7
                width: rocker.checked ? 3 : 8; height: 8
                color: rocker.checked ? socket.light : "transparent"
                radius: rocker.checked ? 1 : 4
                border.color: rocker.checked ? socket.light : "#a4aeb6"
            }
            Rectangle {
                x: rocker.checked ? 18 : 2; y: rocker.down ? 3 : 2
                width: 20; height: 17; radius: 2
                border.color: rocker.checked ? "#e7e3cd" : "#8f969e"
                gradient: Gradient {
                    GradientStop { position: 0; color: rocker.checked ? "#eae6d4" : "#969ca4" }
                    GradientStop { position: 1; color: rocker.checked ? "#b4ae9c" : "#565b65" }
                }
                Row {
                    anchors.centerIn: parent; spacing: 2
                    Repeater {
                        model: 3
                        Rectangle { width: 1; height: 8; color: "#70000000" }
                    }
                }
            }
        }
        Label {
            id: label
            visible: !rocker.indicatorOnly
            x: 50; height: parent.height; width: Math.max(0,parent.width-x-2)
            text: rocker.text; color: rocker.checked && rocker.caution ? "#ffaf92" : "#e0e5e8"
            Tip { shown: rocker.hovered && label.truncated; text: rocker.text }
        }
    }
}

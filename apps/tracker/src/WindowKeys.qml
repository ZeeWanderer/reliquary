pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: keys
    required property Window host
    signal toggleMaximized()
    readonly property bool restore: host.visibility === Window.Maximized || host.visibility === Window.FullScreen
    implicitWidth: buttons.width + 8
    implicitHeight: 40
    radius: 6; color: "#122925"; border.color: "#536f68"

    component Key: AbstractButton {
        id: button
        hoverEnabled: true
        required property string label
        property bool closeKey: false
        readonly property bool red: closeKey && (hovered || down)
        readonly property color ink: red ? "#fff5db" : "#443521"
        width: 35; height: 32; padding: 0
        Accessible.name: label
        CardHint { offered: button.hovered && !button.down; text: button.label }
        background: Rectangle {
            radius: 4; color: button.red ? "#692818" : "#785228"
            Rectangle {
                anchors.fill: parent
                anchors.topMargin: button.down ? 2 : 0
                anchors.bottomMargin: button.down ? 0 : 2
                radius: 4
                gradient: Gradient {
                    GradientStop { position: 0; color: button.red ? "#ffc39a" : "#fff1c8" }
                    GradientStop { position: 0.12; color: button.red ? "#de6b43" : "#ebcf94" }
                    GradientStop { position: 0.8; color: button.red ? "#a33e28" : "#bd9254" }
                    GradientStop { position: 1; color: button.red ? "#ce5c36" : "#e3c183" }
                }
                Rectangle {
                    anchors.fill: parent; radius: 4
                    color: button.down ? "#27000000" : button.hovered && !button.red ? "#30ffffff" : "transparent"
                    border.width: button.visualFocus ? 2 : 0; border.color: "#fffce1"
                }
            }
        }
    }
    Row {
        id: buttons
        anchors.centerIn: parent
        spacing: 2
        Key {
            id: minimize
            objectName: "minimizeButton"
            label: "Minimize"
            onClicked: keys.host.showMinimized()
            Rectangle {
                anchors.centerIn: parent; anchors.verticalCenterOffset: minimize.down ? 3 : 1
                width: 13; height: 2; color: minimize.ink
            }
        }
        Key {
            id: maximize
            objectName: "maximizeButton"
            label: keys.host.visibility === Window.FullScreen ? "Exit full screen" : keys.restore ? "Restore" : "Maximize"
            onClicked: keys.toggleMaximized()
            Item {
                anchors.centerIn: parent; anchors.verticalCenterOffset: maximize.down ? 1 : -1
                width: 14; height: 12
                Rectangle {
                    visible: keys.restore; x: 3; width: 11; height: 9
                    color: "transparent"; border.width: 2; border.color: maximize.ink
                }
                Rectangle {
                    anchors.left: parent.left; anchors.bottom: parent.bottom
                    width: keys.restore ? 11 : 14; height: keys.restore ? 9 : 12
                    color: keys.restore ? "#d6b479" : "transparent"
                    border.width: 2; border.color: maximize.ink
                }
            }
        }
        Key {
            id: dismiss
            objectName: "closeButton"
            label: "Close"; closeKey: true
            onClicked: keys.host.close()
            Repeater {
                model: [-45,45]
                Rectangle {
                    required property int modelData
                    anchors.centerIn: parent; anchors.verticalCenterOffset: dismiss.down ? 1 : -1
                    width: 16; height: 2; color: dismiss.ink; rotation: modelData; antialiasing: true
                }
            }
        }
    }
}

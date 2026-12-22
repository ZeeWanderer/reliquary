pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

ScrollSurface {
    id: track
    blocked: rail.pressed
    ScrollRail {
        id: rail
        surface: track
        handle: grip
        visible: enabled
        anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
        anchors.margins: 5; width: 14
        Rectangle {
            anchors.centerIn: parent; height: parent.height; radius: 4; width: 8
            color: "#0e0f15"; border.color: "#191a21"
        }
        Rectangle {
            id: grip
            width: 10; radius: 5; anchors.horizontalCenter: parent.horizontalCenter
            height: Math.min(parent.height,Math.max(28,parent.height*track.view.height/Math.max(1,track.view.contentHeight)))
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#696b79" }
                GradientStop { position: 0.33; color: rail.pressed ? "#aeafc1" : "#c4c5d6" }
                GradientStop { position: 0.7; color: "#9697a7" }
                GradientStop { position: 1; color: "#565765" }
            }
            Column {
                anchors.centerIn: parent; spacing: 1
                Repeater {
                    model: 3
                    Rectangle {
                        width: 6; height: 2; color: "#55ffffff"
                        Rectangle { width: parent.width; height: 1; color: "#555662" }
                    }
                }
            }
        }
    }
}

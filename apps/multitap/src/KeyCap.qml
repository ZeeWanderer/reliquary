pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Multitap.Panel

Item {
    id: cap
    required property T.Control control
    required property bool down
    property color face: "#575864"
    property int corners: 8
    readonly property int travel: down ? Faceplate.KeyDrop - 1 : 0
    readonly property color plastic: control.enabled ? face : Qt.tint(face, "#78303039")

    Rectangle {
        anchors.fill: parent; anchors.margins: -1; anchors.bottomMargin: -Faceplate.KeyDrop-1
        radius: cap.corners+1; color: "#15151c"; antialiasing: true
    }
    Rectangle {
        anchors.fill: parent; anchors.topMargin: cap.travel; anchors.bottomMargin: -Faceplate.KeyDrop
        radius: cap.corners; antialiasing: true
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Qt.darker(cap.plastic,1.35) }
            GradientStop { position: 0.22; color: Qt.darker(cap.plastic,1.62) }
            GradientStop { position: 1; color: Qt.darker(cap.plastic,1.91) }
        }
    }
    Rectangle {
        y: cap.travel; width: parent.width; height: parent.height; radius: cap.corners
        antialiasing: true
        border.color: cap.control.visualFocus ? "#fff2bc" : "transparent"
        border.width: cap.control.visualFocus ? 2 : 0
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.lighter(cap.plastic, cap.control.hovered?1.50:1.36) }
            GradientStop { position: 0.10; color: Qt.lighter(cap.plastic, cap.control.hovered?1.33:1.16) }
            GradientStop { position: 0.8; color: cap.plastic }
            GradientStop { position: 1; color: Qt.darker(cap.plastic,1.1) }
        }
    }
}

import QtQuick
import Multitap.Panel

// A loose panel sits above the controls. Keep the shadow clear of its text.
Item {
    id: panel
    property int radius: 11
    property color face: "#30303c"
    Rectangle {
        x: 1; y: Faceplate.KeyDrop + 1
        width: parent.width+3; height: parent.height+3
        radius: panel.radius+2; color: "#4006060c"
    }
    Rectangle {
        anchors.fill: parent; anchors.margins: -1; anchors.bottomMargin: -Faceplate.KeyDrop-1
        radius: panel.radius+1; color: "#111119"
    }
    Rectangle {
        anchors.fill: parent; radius: panel.radius
        gradient: Gradient {
            GradientStop { position: 0; color: "#93949f" }
            GradientStop { position: 0.22; color: "#5b5c68" }
            GradientStop { position: 1; color: "#21212b" }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: 1; radius: panel.radius-1
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.lighter(panel.face,1.18) }
                GradientStop { position: 1; color: Qt.darker(panel.face,1.24) }
            }
        }
    }
}

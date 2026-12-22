pragma ComponentBehavior: Bound
import QtQuick
import Multitap.Panel

Faceplate {
    required property int footerCenter
    Legend {
        x: 66; y: 16
        color: "#e2e2ed"; text: "MULTITAP"
        font.pixelSize: 27; font.weight: Font.Black; font.italic: true; font.letterSpacing: -1.4
        style: Text.Sunken; styleColor: "#99000000"
    }
    Row {
        y: parent.footerCenter-7; anchors.horizontalCenter: parent.horizontalCenter; spacing: 4
        Repeater {
            model: 10
            Rectangle {
                width: 3; height: 14; radius: 1.5; color: "#595964"
                Rectangle { width: parent.width; height: parent.height-1; radius: 1.5; color: "#111117" }
            }
        }
    }
}

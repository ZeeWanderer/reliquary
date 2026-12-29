pragma ComponentBehavior: Bound
import QtQuick
import Multitap.Panel

Faceplate {
    id: shell
    required property Window host
    property string heading: "MULTITAP"
    property int footerCenter: 0
    signal minimize()
    signal maximize()
    Legend {
        x: 66; y: 16
        color: "#e2e2ed"; text: shell.heading
        font.pixelSize: 27; font.weight: Font.Black; font.italic: true; font.letterSpacing: -1.4
        style: Text.Sunken; styleColor: "#99000000"
    }
    MouseArea {
        x: 10; y: 10; width: parent.width-110; height: 47
        onPressed: shell.host.startSystemMove()
        onDoubleClicked: shell.maximize()
    }
    Key {
        objectName: "minimizeButton"
        x: parent.width-96; y: 20; width: 30; faceHeight: 26; corners: 10
        glyph: "minimize"; hint: "Minimize"; onClicked: shell.minimize()
    }
    Key {
        objectName: "closeButton"
        x: parent.width-58; y: 20; width: 30; faceHeight: 26; corners: 10; ink: "#ffb3ac"
        glyph: "close"; hint: "Close"; onClicked: shell.host.close()
    }
    Row {
        visible: shell.footerCenter>0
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

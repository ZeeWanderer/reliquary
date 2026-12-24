import QtQuick

Rectangle {
    id: plate
    property alias text: ink.text
    property bool warning: false
    implicitWidth: ink.implicitWidth+32
    implicitHeight: 25
    radius: 3
    color: "#17181b"
    border.color: "#08090b"
    Rectangle {
        anchors.fill: parent; anchors.margins: 2
        gradient: Gradient {
            GradientStop { position: 0; color: plate.warning ? "#ffc1a7" : "#e6dfca" }
            GradientStop { position: 1; color: plate.warning ? "#db9576" : "#c6bfab" }
        }
        radius: 2
        Label {
            id: ink
            anchors.fill: parent; anchors.leftMargin: 9; anchors.rightMargin: 6
            font.pixelSize: 11; font.weight: Font.Black; font.letterSpacing: 1.2
            color: "#302d29"; font.capitalization: Font.AllUppercase
        }
    }
}

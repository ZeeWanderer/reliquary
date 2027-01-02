import QtQuick

Rectangle {
    id: led
    property color light: "#ffae67"
    width: 10
    height: width
    radius: width / 2
    color: "#101519"
    border.color: "#63676b"
    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: width / 2
        color: led.light
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 1
            width: parent.width * .5
            height: 1
            color: "#88ffffff"
        }
    }
}

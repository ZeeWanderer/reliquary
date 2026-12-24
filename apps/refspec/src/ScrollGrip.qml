import QtQuick

Rectangle {
    id: cap
    objectName: "scrollGrip"
    property bool horizontal: false
    required property bool pressed
    required property bool hovered
    implicitHeight: 10; implicitWidth: 10
    radius: 2; border.color: "#080a0e"
    gradient: Gradient {
        orientation: cap.horizontal ? Gradient.Vertical : Gradient.Horizontal
        GradientStop { position: 0; color: cap.pressed ? "#ffe5a1" : cap.hovered ? "#e0e3ea" : "#b4b9c1" }
        GradientStop { position: 0.35; color: cap.pressed ? "#ecb662" : cap.hovered ? "#adb4c1" : "#8a919b" }
        GradientStop { position: 1; color: cap.pressed ? "#ac6a32" : cap.hovered ? "#727885" : "#565d6a" }
    }
    Rectangle {
        x: 2; y: 1; width: parent.width-4; height: 1
        color: "#70ffffff"
    }
    Column {
        anchors.centerIn: parent
        visible: (cap.horizontal ? cap.width : cap.height)>=20
        rotation: cap.horizontal ? 90 : 0
        spacing: 1
        Repeater {
            model: 3
            Rectangle {
                width: 6; height: 2; color: "#30343b"
                Rectangle { y: 1; width: parent.width; height: 1; color: "#52ffffff" }
            }
        }
    }
}

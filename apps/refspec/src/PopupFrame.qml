import QtQuick

Rectangle {
    id: trim
    property bool lifted: false
    Rectangle {
        z: -1; visible: trim.lifted
        x: -3; y: 4; width: trim.width+6; height: trim.height+2; radius: 10; color: "#62000000"
    }
    Rectangle {
        z: -1; visible: trim.lifted
        x: -1; y: 3; width: trim.width+2; height: trim.height+1; radius: 9; color: "#76040607"
    }
    radius: 8; color: "#0e1115"; border.color: "#171a1e"
    Rectangle {
        anchors.fill: parent; anchors.margins: 1; anchors.bottomMargin: 4
        radius: 7; border.color: "#797b82"
        gradient: Gradient {
            GradientStop { position: 0; color: "#51535c" }
            GradientStop { position: 0.21; color: "#35383f" }
            GradientStop { position: 1; color: "#292c32" }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: 5; radius: 4
            color: "#1b2025"; border.color: "#101317"
        }
    }
}

import QtQuick

Item {
    id: mark
    required property color ink
    implicitWidth: 16
    implicitHeight: 16
    rotation: 45
    Rectangle { anchors.centerIn: parent; width: parent.width; height: 2; color: mark.ink; antialiasing: true }
    Rectangle { anchors.centerIn: parent; width: 2; height: parent.height; color: mark.ink; antialiasing: true }
}

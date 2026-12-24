import QtQuick

// A flush smoked lens with its highlight below the recessed top edge.
Rectangle {
    id: lens
    readonly property color mint: "#a7e2c9"
    property bool illuminated: false
    radius: 4
    color: "#111417"
    border.color: "#080a0d"
    Rectangle {
        anchors.fill: parent; anchors.margins: 2
        radius: 2
        gradient: Gradient {
            GradientStop { position: 0; color: "#090e10" }
            GradientStop { position: 0.32; color: lens.illuminated ? "#233331" : "#182123" }
            GradientStop { position: 1; color: lens.illuminated ? "#192825" : "#101819" }
        }
    }
    Rectangle { x: 3; y: 2; height: 1; width: parent.width-6; color: "#20ecffff" }
    Rectangle { x: 2; y: parent.height-1; width: parent.width-4; height: 1; color: "#53798186" }
}

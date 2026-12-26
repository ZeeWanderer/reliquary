pragma ComponentBehavior: Bound
import QtQuick

// The map is stationary under the glass. Only the metal shoes and their
// engraved end marks may be opaque, and both sit outside the map.
Item {
    id: cursor
    required property real runnerWidth
    required property bool pressed
    required property bool hovered
    readonly property color face: pressed ? "#eeb762" : hovered ? "#d5dbe4" : "#a5acb7"
    readonly property color edge: pressed ? "#ffebb1" : hovered ? "#ffffff" : "#e0e6ec"

    Rectangle {
        id: glass
        objectName: "mapGlass"
        anchors.fill: parent
        anchors.leftMargin: cursor.runnerWidth; anchors.rightMargin: cursor.runnerWidth
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#14e4f1ff" }
            GradientStop { position: 0.24; color: "#2bdeeaff" }
            GradientStop { position: 0.29; color: "#1ccde2f5" }
            GradientStop { position: 1; color: "#10adcef0" }
        }
        Rectangle { width: parent.width; height: 1; color: "#60ffffff" }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: "#35ffffff" }
        Rectangle { y: parent.height; width: parent.width; height: 1; color: "#3501070c" }
    }
    Repeater {
        model: 2
        Item {
            id: runner
            required property int index
            objectName: "mapRunner"+index
            x: index ? cursor.width-width : 0
            width: cursor.runnerWidth; height: cursor.height
            Rectangle {
                y: 2; width: parent.width; height: parent.height
                radius: 1; color: "#af030507"
            }
            Rectangle {
                width: parent.width; height: parent.height; radius: 1
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: cursor.edge }
                    GradientStop { position: 0.33; color: cursor.face }
                    GradientStop { position: 0.75; color: Qt.darker(cursor.face,1.45) }
                    GradientStop { position: 1; color: "#272c33" }
                }
                Rectangle { width: parent.width; height: 1; color: cursor.edge }
                Rectangle { y: parent.height-2; width: parent.width; height: 2; color: "#7e10141a" }
            }
            // Paired index marks point inward at the limits of the viewport.
            Repeater {
                model: 2
                Rectangle {
                    required property int index
                    x: runner.index ? 0 : 1
                    y: index ? runner.height-5 : 3
                    width: runner.width-1; height: 1; color: "#262a30"
                    Rectangle { y: 1; width: parent.width; height: 1; color: cursor.edge }
                }
            }
            Column {
                anchors.centerIn: parent; spacing: 1
                visible: runner.height>=22
                Repeater {
                    model: 3
                    Rectangle {
                        width: 3; height: 2; color: "#343942"
                        Rectangle { y: 1; width: parent.width; height: 1; color: cursor.edge }
                    }
                }
            }
        }
    }
}

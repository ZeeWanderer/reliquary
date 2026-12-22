pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: socket
    required property color accent
    required property string symbol
    readonly property bool open: !symbol
    readonly property int inlay: open ? 5 : 4
    readonly property int lightAngle: -37
    width: open ? 56 : 44
    height: width

    component Ring: Rectangle {
        anchors.fill: parent
        radius: width/2
        antialiasing: true
    }
    // The collar stands proud of the panel. Only the holes inside it
    // catch light on their lower edges.
    Ring {
        anchors.margins: -1
        anchors.rightMargin: -2; anchors.bottomMargin: -3
        color: "#b509090e"
    }
    Ring {
        rotation: socket.lightAngle
        gradient: Gradient {
            GradientStop { position: 0; color: "#9a9ba4" }
            GradientStop { position: 0.14; color: "#62636f" }
            GradientStop { position: 0.48; color: "#383942" }
            GradientStop { position: 0.87; color: "#17171d" }
            GradientStop { position: 1; color: "#14141a" }
        }
    }
    Ring { anchors.margins: 2; color: "#15151c" }
    Ring {
        anchors.margins: socket.inlay
        rotation: socket.lightAngle
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.lighter(socket.accent,1.12) }
            GradientStop { position: 0.40; color: socket.accent }
            GradientStop { position: 1; color: Qt.darker(socket.accent,1.18) }
        }
    }
    Ring {
        anchors.margins: socket.inlay + 2
        gradient: Gradient {
            GradientStop { position: 0; color: "#06060a" }
            GradientStop { position: 0.25; color: "#16151a" }
            GradientStop { position: 0.65; color: "#28282f" }
            GradientStop { position: 1; color: "#19191f" }
        }
        border.color: "#ad08080b"
        Glyph { anchors.centerIn: parent; visible: !socket.open; ink: socket.accent; symbol: socket.symbol }
        Rectangle {
            visible: socket.open
            anchors.horizontalCenter: parent.horizontalCenter; y: 2
            width: 10; height: 6; bottomLeftRadius: 2; bottomRightRadius: 2
            color: "#47474e"
            Rectangle { width: 10; height: 5; bottomLeftRadius: 2; bottomRightRadius: 2; color: "#040405" }
        }
        Repeater {
            model: socket.open ? 6 : 0
            Rectangle {
                required property int index
                width: 5; height: 5; radius: 2.5; color: "#65656e"
                x: 18.5+[-13,-8,8,13,0,0][index]
                y: 19.5+[-5,7,7,-5,-7,7][index]
                Rectangle { y: -1; width: 5; height: 5; radius: 2.5; color: "#030304" }
            }
        }
    }
}

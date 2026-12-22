import QtQuick

Rectangle {
    id: well
    property real depth: 8
    property color liningColor: "#282831"
    radius: 13
    antialiasing: true
    // A shadow falls into the top edge. The lower edge catches the same
    // light as the shell. Children clip within the flat part of the recess.
    gradient: Gradient {
        GradientStop { position: 0; color: "#101015" }
        GradientStop { position: 0.7; color: "#24242c" }
        GradientStop { position: 1; color: "#54545f" }
    }
    Rectangle {
        id: lining
        anchors.fill: parent; anchors.margins: 1
        radius: well.radius-1
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Qt.darker(well.liningColor,1.7) }
            GradientStop {
                position: Math.min(0.5, 0.75*well.depth/Math.max(1,lining.width))
                color: Qt.lighter(well.liningColor,1.15)
            }
            GradientStop { position: 1; color: Qt.darker(well.liningColor,1.13) }
        }
        Rectangle {
            anchors.fill: parent; radius: lining.radius
            gradient: Gradient {
                GradientStop { position: 0; color: "#b90b0b0f" }
                GradientStop { position: Math.min(1,well.depth/Math.max(1,lining.height)); color: "#00101014" }
                GradientStop { position: 1; color: "#00101014" }
            }
        }
    }
}

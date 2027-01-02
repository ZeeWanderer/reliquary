import QtQuick

Rectangle {
    id: well
    property color base: "#181f24"
    radius: 10
    color: "#111518"
    Rectangle {
        x: 0
        y: 1.5
        width: parent.width
        height: parent.height
        radius: well.radius
        color: "#586068"
        z: -1
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: well.radius - 1
        gradient: Gradient {
            GradientStop {
                position: 0
                color: Qt.darker(well.base, 1.64)
            }
            GradientStop {
                position: .09
                color: well.base
            }
            GradientStop {
                position: .98
                color: Qt.lighter(well.base, 1.08)
            }
            GradientStop {
                position: 1
                color: well.base
            }
        }
    }
}

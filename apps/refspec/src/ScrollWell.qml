import QtQuick

Rectangle {
    property bool horizontal: false
    implicitWidth: 14; implicitHeight: 14
    border.color: "#080a0d"
    gradient: Gradient {
        orientation: horizontal ? Gradient.Vertical : Gradient.Horizontal
        GradientStop { position: 0; color: "#07090c" }
        GradientStop { position: 0.28; color: "#101216" }
        GradientStop { position: 0.9; color: "#22262b" }
        GradientStop { position: 1; color: "#464950" }
    }
}

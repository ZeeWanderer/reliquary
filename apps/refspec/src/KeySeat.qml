pragma ComponentBehavior: Bound
import QtQuick

// The cap travels inside a fixed socket. At the latched stop the near
// wall hides the cap's lower bevel and catches light from above.
Rectangle {
    id: seat
    required property bool latched
    required property bool focused

    readonly property alias aperture: opening
    radius: 5
    color: "#0d0e12"
    border.color: focused ? "#fff4c9" : latched ? "transparent" : "#13161a"
    gradient: latched && !focused ? rim : null
    Gradient {
        id: rim
        GradientStop { position: 0.8; color: seat.color }
        GradientStop { position: 1; color: "#565861" }
    }
    Rectangle {
        visible: seat.latched && !seat.focused
        anchors.fill: parent; anchors.bottomMargin: 1
        radius: seat.radius; color: seat.color
    }
    Item {
        id: opening
        width: seat.width; height: seat.height-2.5
        clip: seat.latched
        z: 1
    }
}

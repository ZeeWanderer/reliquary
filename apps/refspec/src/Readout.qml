import QtQuick

// A flush smoked lens with its highlight below the recessed top edge.
Rectangle {
    id: lens
    enum Light { Mint, Amber, White, Red }
    property int backlight: Readout.Mint
    property bool dimmed: false
    property bool illuminated: false
    readonly property color mint: "#a7e2c9"
    // A single lamp drives the entire aperture, including the dark glass.
    readonly property color light: backlight===Readout.Amber ? "#ffbf65" :
                                   backlight===Readout.Red ? "#ffa18a" :
                                   backlight===Readout.White ? "#e2efff" : mint
    readonly property color ink: dimmed ? Qt.tint("#15171a",Qt.alpha(light,0.70)) : light
    readonly property color glass: Qt.tint("#06090d",Qt.alpha(light,dimmed ? 0.065 : illuminated ? 0.19 : 0.13))
    radius: 4
    color: "#111417"
    border.color: "#080a0d"
    Rectangle {
        anchors.fill: parent; anchors.margins: 2
        radius: 2
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.darker(lens.glass,2.1) }
            GradientStop { position: 0.32; color: lens.glass }
            GradientStop { position: 1; color: Qt.darker(lens.glass,1.42) }
        }
    }
    Rectangle { x: 3; y: 2; height: 1; width: parent.width-6; color: "#20ffffff" }
    Rectangle { x: 2; y: parent.height-1; width: parent.width-4; height: 1; color: "#53818181" }
}

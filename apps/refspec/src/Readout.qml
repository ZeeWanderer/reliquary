pragma ComponentBehavior: Bound
import QtQuick

// A fixed mask, a recessed emitter and a cover. Keep the original glyphs
// on the scene graph. Only their low frequency spill needs a texture.
Rectangle {
    id: lens
    enum Light { Mint, Amber, White, Red }
    default property alias display: emitter.data
    property int backlight: Readout.Mint
    property bool dimmed: false
    property bool illuminated: true
    readonly property color mint: "#a0f6d6"
    readonly property color light: backlight===Readout.Amber ? "#ffbb58" :
                                   backlight===Readout.Red ? "#ff886b" :
                                   backlight===Readout.White ? "#d8eaff" : "#72f1c2"
    readonly property color ink: !illuminated ? "transparent" :
        dimmed ? Qt.tint("#12181a",Qt.alpha(light,0.68)) :
        backlight===Readout.Amber ? "#ffd18f" : backlight===Readout.Red ? "#ffaf9c" :
        backlight===Readout.White ? "#e5f1ff" : mint
    readonly property color glass: Qt.tint("#070b0f",Qt.alpha(light,illuminated ? 0.075 : 0))
    radius: 4
    color: "#101317"
    border.color: "#07090b"
    Rectangle {
        anchors.fill: parent; anchors.margins: 2
        radius: 2
        gradient: Gradient {
            GradientStop { position: 0; color: "#04070a" }
            GradientStop { position: 0.24; color: Qt.darker(lens.glass,1.24) }
            GradientStop { position: 0.7; color: lens.glass }
            GradientStop { position: 1; color: Qt.darker(lens.glass,1.6) }
        }
    }
    Loader {
        anchors.fill: parent
        active: lens.visible && lens.illuminated && !lens.dimmed && emitter.children.length>0 &&
                width>4 && height>4 && GraphicsInfo.api!==GraphicsInfo.Software
        sourceComponent: ShaderEffect {
            readonly property color tint: lens.light
            readonly property variant source: ShaderEffectSource {
                sourceItem: emitter
                visible: false
                smooth: true
                textureSize: Qt.size(Math.ceil(lens.width/2),Math.ceil(lens.height/2))
            }
            fragmentShader: "qrc:/phosphor.frag.qsb"
        }
    }
    Item {
        id: emitter
        anchors.fill: parent
        readonly property color ink: lens.ink
        opacity: lens.illuminated ? 1 : 0
    }
    // The weak reflection passes in front of the emitting plane.
    Rectangle {
        x: 2; y: 2; width: parent.width-4; height: Math.round(parent.height*0.42)
        radius: 2
        gradient: Gradient {
            GradientStop { position: 0; color: "#1ac2d2df" }
            GradientStop { position: 0.2; color: "#0ec2d2df" }
            GradientStop { position: 1; color: "#04c2d2df" }
        }
    }
    Rectangle { x: 3; y: 2; height: 1; width: parent.width-6; color: "#1cffffff" }
    Rectangle { x: 2; y: parent.height-1; width: parent.width-4; height: 1; color: "#5f9ba3a8" }
}

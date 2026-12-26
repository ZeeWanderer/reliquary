pragma ComponentBehavior: Bound
import QtQuick

// Draw only the lens and a small fringe. No source texture, layer or timer.
Loader {
    id: lens
    required property color tint
    property bool strip: false
    property real power: 1
    sourceComponent: GraphicsInfo.api===GraphicsInfo.Vulkan || GraphicsInfo.api===GraphicsInfo.Metal
                     ? hardware : GraphicsInfo.api===GraphicsInfo.Software ? software : null
    Component {
        id: hardware
        ShaderEffect {
            readonly property vector2d extent: Qt.vector2d(width,height)
            readonly property color tint: lens.tint
            readonly property real power: lens.power
            readonly property bool strip: lens.strip
            fragmentShader: "qrc:/indicator.frag.qsb"
        }
    }
    // Qt's software adaptation cannot execute a ShaderEffect.
    Component {
        id: software
        Canvas {
            readonly property color light: lens.tint
            readonly property bool lit: lens.power>0
            onLightChanged: requestPaint()
            onLitChanged: requestPaint()
            onWidthChanged: requestPaint()
            onPaint: {
                const c=getContext("2d")
                c.reset()
                c.lineWidth=1
                c.strokeStyle="#14191e"
                if (lens.strip) {
                    c.fillStyle=Qt.alpha(light,.24)
                    c.fillRect(4,5,width-8,6)
                    c.fillStyle=Qt.alpha(light,.5)
                    c.fillRect(5,6,width-10,4)
                    c.fillStyle=Qt.tint(light,"#45ffffff")
                    c.fillRect(6,8,width-12,1)
                    c.fillStyle=Qt.tint(light,"#c8ffffff")
                    c.fillRect(6,7,width-12,1)
                } else {
                    const g=c.createRadialGradient(18,14,0,18,14,6)
                    g.addColorStop(0,lit ? "#ffffff" : "#59626a")
                    g.addColorStop(0.75,lit ? light : "#23272c")
                    g.addColorStop(1,lit ? light : "#171b1e")
                    c.fillStyle=g
                    c.beginPath()
                    c.moveTo(11,10.5); c.lineTo(19,10.5)
                    c.quadraticCurveTo(21.5,10.5,21.5,13)
                    c.lineTo(21.5,21); c.closePath()
                    c.fill(); c.stroke()
                }
            }
        }
    }
}

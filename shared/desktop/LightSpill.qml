pragma ComponentBehavior: Bound
import QtQuick

// Place behind the emitter. Its sharp foreground stays on the main scene.
Loader {
    id: spill
    required property Item emitter
    required property color light
    property bool lit: true
    anchors.fill: parent
    active: lit && visible && width>4 && height>4 && emitter.children.length>0 &&
            (GraphicsInfo.api===GraphicsInfo.Vulkan || GraphicsInfo.api===GraphicsInfo.Metal)
    sourceComponent: ShaderEffect {
        id: glow
        readonly property color tint: spill.light
        readonly property size maskSize: Qt.size(Math.ceil(spill.width/2),Math.ceil(spill.height/2))
        // Pack the footprint and edge scale once per resize.
        readonly property vector4d footprint: Qt.vector4d(1.12/maskSize.width, 0.72/maskSize.height,
                                                          maskSize.width, maskSize.height)
        readonly property variant source: ShaderEffectSource {
            sourceItem: spill.emitter
            visible: false
            smooth: true
            textureSize: glow.maskSize
        }
        fragmentShader: "qrc:/phosphor.frag.qsb"
    }
}

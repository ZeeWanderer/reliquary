pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import Reliquary.Desktop

Item {
    id: cabinet
    readonly property var metalFinish: Window.window?.metalFinish ?? Materials.builtin("classic").metal
    required property Window host
    required property int headerHeight
    required property bool framed
    readonly property int rim: framed ? 15 : 0
    readonly property int base: framed ? 21 : 0
    readonly property int corner: framed ? 10 : 0

    // The two rolled edges and the lip around the worktop are part of the
    // case. At full size only the header and oak surface remain.
    Rectangle {
        anchors.fill: parent
        anchors.bottomMargin: cabinet.framed ? 3 : 0
        radius: cabinet.corner
        border.width: cabinet.framed ? 1 : 0
        border.color: cabinet.metalFinish.outline
        gradient: Gradient {
            GradientStop { position: 0; color: cabinet.metalFinish.crown }
            GradientStop { position: 0.12; color: cabinet.metalFinish.enamel }
            GradientStop { position: 0.9; color: cabinet.metalFinish.lower }
            GradientStop { position: 1; color: cabinet.metalFinish.bevel }
        }
    }
    Rectangle {
        visible: cabinet.framed
        anchors.fill: parent; anchors.topMargin: 3
        z: -1; radius: cabinet.corner
        color: cabinet.metalFinish.depth
    }
    Rectangle {
        visible: cabinet.framed
        anchors.fill: parent; anchors.margins: 1; anchors.bottomMargin: 4
        radius: cabinet.corner-1; color: "transparent"
        border.color: cabinet.metalFinish.rim
    }
    Rectangle {
        visible: cabinet.framed
        anchors.fill: parent; anchors.margins: 3; anchors.bottomMargin: 5
        radius: cabinet.corner-3; color: "transparent"
        border.color: "#2a95b6a5"
    }
    Image {
        anchors.fill: parent; anchors.margins: cabinet.framed ? 4 : 0
        anchors.bottomMargin: cabinet.framed ? 6 : 0
        source: "qrc:/materials/steel.png"; fillMode: Image.Tile
    }

    Rectangle {
        visible: cabinet.framed
        anchors.fill: worktop; anchors.margins: -3
        radius: cabinet.framed ? 5 : 0
        gradient: Gradient {
            GradientStop { position: 0; color: cabinet.metalFinish.recess }
            GradientStop { position: 0.95; color: cabinet.metalFinish.lip }
            GradientStop { position: 1; color: cabinet.metalFinish.glint }
        }
        Rectangle {
            anchors.fill: parent; anchors.margins: 1
            color: "#121f1b"; radius: cabinet.framed ? 4 : 0
        }
    }
    Item {
        id: worktop
        objectName: "oakSurface"
        anchors.fill: parent; anchors.margins: cabinet.rim
        anchors.bottomMargin: cabinet.base; anchors.topMargin: cabinet.headerHeight
        Image { anchors.fill: parent; source: "qrc:/materials/oak.png"; fillMode: Image.Tile }
        Rectangle { anchors.fill: parent; color: cabinet.metalFinish.stain }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#371b0801" }
                GradientStop { position: 0.12; color: "#00f6af71" }
                GradientStop { position: 1; color: "#41180400" }
            }
        }
        component Shade: Rectangle {
            id: shade
            property bool sideways: false
            gradient: Gradient {
                orientation: shade.sideways ? Gradient.Horizontal : Gradient.Vertical
                GradientStop { position: 0; color: "#a6100601" }
                GradientStop { position: 0.33; color: "#4b1b0a00" }
                GradientStop { position: 1; color: "#001b0a00" }
            }
        }
        Shade { width: parent.width; height: 13 }
        Shade { visible: cabinet.framed; width: parent.width; height: 8; rotation: 180; anchors.bottom: parent.bottom }
        Repeater {
            model: cabinet.framed ? 2 : 0
            Shade {
                required property int index
                x: index ? worktop.width - width : 0
                width: 10; height: worktop.height
                sideways: true
                rotation: index ? 180 : 0
            }
        }
    }

    // Flush slotted brass fasteners at the ends of the upper and lower rails.
    Repeater {
        model: cabinet.framed ? 4 : 0
        Rectangle {
            id: screw
            required property int index
            width: 10; height: 10; radius: 5
            x: index % 2 ? cabinet.width - 19 : 9
            y: index < 2 ? cabinet.headerHeight/2 - 5 : cabinet.height - 16
            color: "#172c26"
            Rectangle {
                anchors.centerIn: parent; width: 8; height: 8; radius: 4
                gradient: Gradient {
                    GradientStop { position: 0; color: "#ffe8ac" }
                    GradientStop { position: 0.45; color: "#c5a063" }
                    GradientStop { position: 1; color: "#856138" }
                }
                Rectangle {
                    width: 6; height: 1; color: "#664623"
                    anchors.centerIn: parent; rotation: screw.index % 2 ? 32 : -25
                }
            }
        }
    }

    Item {
        id: grips
        objectName: "resizeGrips"
        visible: cabinet.framed
        anchors.fill: parent
        readonly property int reach: 16
        readonly property int thickness: 8
        Repeater {
            model: [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge,
                    Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge,
                    Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge]
            ResizeHandle {
                host: cabinet.host
                width: diagonal ? grips.reach : horizontal ? grips.thickness : grips.width - 2*grips.reach
                height: diagonal ? grips.reach : vertical ? grips.thickness : grips.height - 2*grips.reach
                x: !horizontal ? grips.reach : isLeft ? 0 : grips.width-width
                y: !vertical ? grips.reach : isTop ? 0 : grips.height-height
            }
        }
    }
}

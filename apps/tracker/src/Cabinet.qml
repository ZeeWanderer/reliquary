pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: cabinet
    required property Window host
    required property int headerHeight
    readonly property bool framed: host.visibility === Window.Windowed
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
        border.color: "#102b28"
        gradient: Gradient {
            GradientStop { position: 0; color: "#365f58" }
            GradientStop { position: 0.12; color: "#244740" }
            GradientStop { position: 0.9; color: "#233f3b" }
            GradientStop { position: 1; color: "#355752" }
        }
    }
    Rectangle {
        visible: cabinet.framed
        anchors.fill: parent; anchors.topMargin: 3
        z: -1; radius: cabinet.corner
        color: "#0c211e"
    }
    Rectangle {
        visible: cabinet.framed
        anchors.fill: parent; anchors.margins: 1; anchors.bottomMargin: 4
        radius: cabinet.corner-1; color: "transparent"
        border.color: "#789089"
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
            GradientStop { position: 0; color: "#122d29" }
            GradientStop { position: 0.95; color: "#47625b" }
            GradientStop { position: 1; color: "#749089" }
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
            MouseArea {
                required property int modelData
                readonly property bool isLeft: !!(modelData & Qt.LeftEdge)
                readonly property bool isTop: !!(modelData & Qt.TopEdge)
                readonly property bool horizontal: !!(modelData & (Qt.LeftEdge | Qt.RightEdge))
                readonly property bool vertical: !!(modelData & (Qt.TopEdge | Qt.BottomEdge))
                readonly property bool diagonal: horizontal && vertical
                width: diagonal ? grips.reach : horizontal ? grips.thickness : grips.width - 2*grips.reach
                height: diagonal ? grips.reach : vertical ? grips.thickness : grips.height - 2*grips.reach
                x: !horizontal ? grips.reach : isLeft ? 0 : grips.width-width
                y: !vertical ? grips.reach : isTop ? 0 : grips.height-height
                cursorShape: diagonal ? (isLeft === isTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor)
                                      : horizontal ? Qt.SizeHorCursor : Qt.SizeVerCursor
                onPressed: cabinet.host.startSystemResize(modelData)
            }
        }
    }
}

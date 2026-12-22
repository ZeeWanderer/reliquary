pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

ScrollSurface {
    id: pane
    blocked: rail.pressed
    default property alias contents: viewport.data
    property bool cabinet: false
    // A sheet already has a writing margin. The tab shares it without
    // allocating an additional column or reflowing the text on overflow.
    property int paperInset: 0
    readonly property bool onPaper: paperInset > 0
    readonly property int overhang: onPaper ? 8 : 0

    Item {
        id: viewport
        anchors.fill: parent
        anchors.rightMargin: pane.onPaper ? pane.paperInset + pane.overhang : rail.width + 4
    }

    // The full travel of either grip maps to the first and last visible positions.
    ScrollRail {
        id: rail
        surface: pane
        handle: grip
        inset: 3
        anchors.right: parent.right
        width: pane.onPaper ? 18 + pane.overhang : pane.cabinet ? 24 : 16
        height: parent.height
        visible: pane.cabinet || pane.travel > 0
        Accessible.name: pane.cabinet ? "Catalogue position" : "Scroll position"

        Loader {
            anchors.fill: parent
            sourceComponent: pane.onPaper ? paperRule : metalRail
        }

        Loader {
            id: grip
            objectName: "scrollGrip"
            visible: rail.enabled
            x: 2; width: parent.width-4
            height: Math.min(Math.max(0, rail.height-2*rail.inset),
                             Math.max(pane.cabinet ? 48 : 32, Math.min(pane.cabinet ? 82 : 54,
                                 rail.height*pane.view.height/Math.max(1,pane.view.contentHeight))))
            sourceComponent: pane.onPaper ? foldedTab : brassGrip
        }
        Component {
            id: paperRule
            Item {
                Rectangle { x: 12; y: 4; width: 1; height: parent.height-8; color: rail.containsMouse ? "#a66e6252" : "#4d947b5a" }
                Repeater {
                    model: 9
                    Rectangle {
                        required property int index
                        width: index % 2 ? 3 : 6; height: 1; x: 13-width
                        y: Math.round(4 + index*(rail.height-9)/8)
                        color: rail.containsMouse ? "#ad675844" : "#68947b5a"
                    }
                }
            }
        }
        Component {
            id: metalRail
            Rectangle {
                radius: 5
                border.color: pane.cabinet ? "#63796d" : "#ab8d5a"
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: pane.cabinet ? "#0e201e" : "#89734e" }
                    GradientStop { position: 0.28; color: pane.cabinet ? "#2c4a43" : "#d3bc8c" }
                    GradientStop { position: 0.8; color: pane.cabinet ? "#32534a" : "#edd6a5" }
                    GradientStop { position: 1; color: pane.cabinet ? "#517268" : "#f6eac5" }
                }
                Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/steel.png"; fillMode: Image.Tile }
                Rectangle {
                    anchors.centerIn: parent
                    height: parent.height - 12; width: pane.cabinet ? 6 : 4; radius: 3
                    color: pane.cabinet ? "#0c211e" : "#91744a"
                    border.color: pane.cabinet ? "#0c1815" : "#785f3c"
                }
                Repeater {
                    model: pane.cabinet ? Math.max(0, Math.floor((rail.height-20)/12)+1) : 0
                    Rectangle {
                        required property int index
                        x: 3; y: 10+index*12; height: 1; width: index % 5 ? 3 : 5
                        color: "#9eab8e"
                    }
                }
            }
        }
        Component {
            id: foldedTab
            Item {
                Rectangle {
                    x: 0; y: 3; width: parent.width; height: parent.height
                    radius: 3; color: "#56341a0e"
                }
                Rectangle {
                    anchors.fill: parent; topRightRadius: 4; bottomRightRadius: 4
                    topLeftRadius: 2; bottomLeftRadius: 2
                    border.color: "#21433d"
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "#668e7b" }
                        GradientStop { position: .08; color: "#437360" }
                        GradientStop { position: .68; color: "#325e52" }
                        GradientStop { position: .74; color: "#224b40" }
                        GradientStop { position: .82; color: "#467567" }
                        GradientStop { position: 1; color: "#376452" }
                    }
                    Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                    Rectangle { x: 1; y: 1; width: parent.width-4; height: 1; color: "#84fff4be" }
                    Grid {
                        anchors.centerIn: parent; anchors.horizontalCenterOffset: -3
                        columns: 2; spacing: 2
                        Repeater {
                            model: 8
                            Rectangle { width: 2; height: 2; radius: 1; color: "#e9d49f" }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent; radius: 3
                        color: rail.pressed ? "#382b1803" : rail.overGrip ? "#24fffbd0" : "transparent"
                    }
                }
            }
        }
        Component {
            id: brassGrip
            Item {
                Rectangle {
                    anchors.fill: parent; anchors.topMargin: 2; anchors.bottomMargin: -2
                    color: "#920c0a04"; radius: 4
                }
                Rectangle {
                    anchors.fill: parent; radius: 4; border.color: "#523819"
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "#987037" }
                        GradientStop { position: 0.13; color: "#fff0b8" }
                        GradientStop { position: 0.35; color: "#e7c07b" }
                        GradientStop { position: 0.82; color: "#b98947" }
                        GradientStop { position: 1; color: "#825627" }
                    }
                    Rectangle {
                        anchors.fill: parent; anchors.margins: 1; radius: 3
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#fff9de" }
                            GradientStop { position: 0.08; color: "#00ffffde" }
                            GradientStop { position: 0.9; color: "#00805a2f" }
                            GradientStop { position: 1; color: "#b15c3818" }
                        }
                    }
                    Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/steel.png"; fillMode: Image.Tile }
                    Column {
                        anchors.centerIn: parent; spacing: 2
                        Repeater {
                            model: pane.cabinet ? 5 : 3
                            Rectangle {
                                width: grip.width-6; height: 3; radius: 1; color: "#ffdfa0"
                                Rectangle { width: parent.width; height: 2; radius: 1; color: "#83572c" }
                            }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent; radius: 4
                        color: rail.pressed ? "#382b1803" : rail.overGrip ? "#44fffbd0" : "transparent"
                    }
                }
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic
import Reliquary.Desktop

Rectangle {
    id: keys
    readonly property var metalFinish: Window.window?.metalFinish ?? Materials.builtin("classic").metal
    required property Window host
    required property WindowPlacement placement
    readonly property bool restore: !placement.framed
    implicitWidth: buttons.width + 8
    implicitHeight: 40
    radius: 6; color: keys.metalFinish.controls; border.color: keys.metalFinish.controlsEdge

    component Key: AbstractButton {
        id: button
        hoverEnabled: true
        required property string label
        property bool closeKey: false
        readonly property bool red: closeKey && (hovered || down)
        readonly property color ink: red ? "#fff5db" : "#443521"
        readonly property int depth: 2
        readonly property int lift: down ? 0 : depth
        width: 35; height: 30 + 2 * depth; padding: 0
        Accessible.name: label
        CardHint { offered: button.hovered && !button.down; text: button.label }
        background: Item {
            // Centre the opening in the bezel. Only the raised cap projects past it.
            Rectangle {
                id: opening
                objectName: "keyOpening"
                y: button.depth; width: parent.width; height: parent.height - 2 * button.depth
                radius: 4; color: button.red ? "#692818" : "#785228"
            }
            Rectangle {
                objectName: "keyFace"
                y: opening.y - button.lift; width: opening.width; height: opening.height
                radius: 4
                gradient: Gradient {
                    GradientStop { position: 0; color: button.red ? "#ffc39a" : "#fff1c8" }
                    GradientStop { position: 0.12; color: button.red ? "#de6b43" : "#ebcf94" }
                    GradientStop { position: 0.8; color: button.red ? "#a33e28" : "#bd9254" }
                    GradientStop { position: 1; color: button.red ? "#ce5c36" : "#e3c183" }
                }
                Rectangle {
                    objectName: "keyShade"
                    anchors.fill: parent; radius: 4
                    color: button.down ? "#27000000" : button.hovered && !button.red ? "#30ffffff" : "transparent"
                }
            }
            Rectangle {
                visible: button.visualFocus
                anchors.fill: parent; radius: 4; color: "transparent"
                border.width: 2; border.color: "#fffce1"
            }
        }
    }
    Row {
        id: buttons
        anchors.centerIn: parent
        spacing: 2
        Key {
            id: minimize
            objectName: "minimizeButton"
            label: "Minimize"
            onClicked: keys.placement.minimize()
            Rectangle {
                objectName: "keyLegend"
                anchors.centerIn: parent; anchors.verticalCenterOffset: 2 - minimize.lift
                width: 13; height: 2; color: minimize.ink
            }
        }
        Key {
            id: maximize
            objectName: "maximizeButton"
            label: keys.placement.fullscreen ? "Exit full screen" : keys.restore ? "Restore" : "Maximize"
            onClicked: keys.placement.toggleMaximized()
            Item {
                objectName: "keyLegend"
                anchors.centerIn: parent; anchors.verticalCenterOffset: -maximize.lift
                width: 14; height: 12
                Rectangle {
                    visible: keys.restore; x: 3; width: 11; height: 9
                    color: "transparent"; border.width: 2; border.color: maximize.ink
                }
                Rectangle {
                    anchors.left: parent.left; anchors.bottom: parent.bottom
                    width: keys.restore ? 11 : 14; height: keys.restore ? 9 : 12
                    color: keys.restore ? "#d6b479" : "transparent"
                    border.width: 2; border.color: maximize.ink
                }
            }
        }
        Key {
            id: dismiss
            objectName: "closeButton"
            label: "Close"; closeKey: true
            onClicked: keys.host.close()
            CrossMark {
                objectName: "keyLegend"
                anchors.centerIn: parent; anchors.verticalCenterOffset: -dismiss.lift
                ink: dismiss.ink
            }
        }
    }
}

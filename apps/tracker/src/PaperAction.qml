pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

// Printed instructions on the sheet. Pressing adds ink without moving the type.
AbstractButton {
    id: action
    readonly property var marksFinish: Window.window?.marksFinish ?? Materials.builtin("classic").marks
    readonly property var paperFinish: Window.window?.paperFinish ?? Materials.builtin("classic").paper
    enum Treatment { Label, Box, BoldBox, Primary }
    property int treatment: PaperAction.Box
    property string hint: ""
    property string symbol: ""
    property int size: 14
    readonly property color ink: down ? action.marksFinish.pressed : hovered ? action.marksFinish.hover : action.marksFinish.action
    hoverEnabled: true
    activeFocusOnTab: true
    implicitHeight: 34
    implicitWidth: Math.max(34, caption.implicitWidth + 22)
    padding: 0
    opacity: enabled ? 1 : 0.48
    CardHint { offered: action.hovered && !action.down; text: action.hint }
    Accessible.name: hint || text
    contentItem: Ink {
        id: caption
        text: action.symbol ? "" : action.text
        horizontalAlignment: Text.AlignHCenter
        font.pixelSize: action.size
        font.bold: true
        color: action.ink
        InkMark {
            anchors.centerIn: parent
            width: 26; ink: action.ink; symbol: action.symbol
        }
    }
    background: Rectangle {
        objectName: "paperImpression"
        radius: action.symbol ? Math.min(width,height)/2 : 2
        color: action.down ? action.marksFinish.impression : action.hovered ? action.marksFinish.wash : "transparent"
        border.width: action.visualFocus || action.treatment === PaperAction.BoldBox ||
                      action.treatment === PaperAction.Primary ? 2 : 1
        border.color: action.visualFocus ? action.marksFinish.focus :
                      action.treatment === PaperAction.Label ? "transparent" : action.ink
        Rectangle {
            visible: action.treatment === PaperAction.Primary
            anchors.fill: parent; anchors.margins: 4
            color: "transparent"; border.color: action.marksFinish.inner
        }
        Image {
            anchors.fill: parent
            opacity: action.paperFinish.wear
            source: action.treatment === PaperAction.Label ? "" : "qrc:/materials/ink.png"
        }
    }
}

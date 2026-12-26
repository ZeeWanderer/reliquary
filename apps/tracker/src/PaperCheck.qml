import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

CheckBox {
    id: check
    readonly property var marksFinish: Window.window?.marksFinish ?? Materials.builtin("classic").marks
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    padding: 0; spacing: 7; implicitHeight: 28
    hoverEnabled: true
    indicator: Rectangle {
        implicitWidth: 17; implicitHeight: 17; radius: 2
        y: Math.round((check.height-height)/2)
        border.color: check.visualFocus ? check.printingFinish.alert : check.printingFinish.check
        border.width: check.visualFocus ? 2 : 1
        color: check.hovered ? check.marksFinish.checkHover : check.marksFinish.checkFill
        Ink {
            visible: check.checked; text: "✓"; font.pixelSize: 21; font.bold: true
            anchors.centerIn: parent; anchors.verticalCenterOffset: -2
            color: check.printingFinish.tick; rotation: -6
        }
    }
    contentItem: Ink {
        leftPadding: check.indicator.width+check.spacing
        text: check.text; color: check.printingFinish.checkLabel; font.pixelSize: check.font.pixelSize
    }
}

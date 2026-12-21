import QtQuick
import QtQuick.Controls.Basic

CheckBox {
    id: check
    padding: 0; spacing: 7; implicitHeight: 28
    hoverEnabled: true
    indicator: Rectangle {
        implicitWidth: 17; implicitHeight: 17; radius: 2
        y: Math.round((check.height-height)/2)
        border.color: check.visualFocus ? "#a64b28" : "#806e4c"
        border.width: check.visualFocus ? 2 : 1
        color: check.hovered ? "#25a58246" : "#35ffffff"
        Ink {
            visible: check.checked; text: "✓"; font.pixelSize: 21; font.bold: true
            anchors.centerIn: parent; anchors.verticalCenterOffset: -2
            color: "#235571"; rotation: -6
        }
    }
    contentItem: Ink {
        leftPadding: check.indicator.width+check.spacing
        text: check.text; color: "#374d45"; font.pixelSize: check.font.pixelSize
    }
}

import QtQuick
import QtQuick.Controls.Basic

MenuItem {
    id: entry
    property string shortcutText: ""
    property bool marked: false
    hoverEnabled: true
    implicitHeight: visible ? 36 : 0
    leftPadding: 31; rightPadding: 11
    indicator: null
    opacity: enabled ? 1 : 0.5
    contentItem: Item {
        Ink {
            width: parent.width - suffix.width - 4; height: parent.height
            color: entry.highlighted ? "#fff6da" : "#243e38"; text: entry.text
            font.bold: true; font.pixelSize: 15
        }
        Ink {
            id: suffix; anchors.right: parent.right; height: parent.height
            text: entry.shortcutText; mono: true; font.pixelSize: 12
            color: entry.highlighted ? "#efdeaa" : "#715e42"
        }
    }
    background: Rectangle {
        radius: 3; color: entry.highlighted ? (entry.down ? "#143731" : "#315d54") : "transparent"
        Rectangle {
            x: 31; width: parent.width - x - 6; height: 1
            anchors.bottom: parent.bottom; color: "#45899b99"
        }
        Rectangle {
            x: 7; height: 7; width: 7; radius: 4; anchors.verticalCenter: parent.verticalCenter
            color: entry.highlighted ? "#f1d9a4" : "#346b59"
            visible: entry.marked || entry.highlighted
        }
    }
}

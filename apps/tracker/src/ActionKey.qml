import QtQuick
import QtQuick.Controls.Basic

Button {
    id: key
    hoverEnabled: true
    property bool dark: false
    property bool flatInk: false
    property string hint: ""
    property int size: 14
    implicitHeight: 34
    implicitWidth: Math.max(34, caption.implicitWidth + 22)
    padding: 0
    activeFocusOnTab: true
    opacity: enabled ? 1 : 0.45
    CardHint { offered: key.hovered && !key.down; text: key.hint }
    Accessible.name: hint || text
    contentItem: Ink {
        id: caption
        horizontalAlignment: Text.AlignHCenter
        text: key.text
        font.pixelSize: key.size
        font.bold: true
        color: (key.dark && !key.flatInk) ? "#fffaec" : key.dark ? "#fff1cf" : "#314c44"
        topPadding: key.down ? 3 : 0
    }
    background: Item {
        Rectangle {
            visible: !key.flatInk
            x: 0; y: 2; width: parent.width; height: parent.height
            radius: 5; color: key.dark ? "#80081614" : "#6043331c"
        }
        Rectangle {
            y: key.down ? 2 : 0
            width: parent.width; height: parent.height
            radius: 5
            border.width: key.visualFocus ? 2 : 1
            border.color: key.visualFocus ? "#fba04c" : key.flatInk ? "transparent" : key.dark ? "#152c29" : "#745e4280"
            gradient: Gradient {
                GradientStop { position: 0; color: key.dark ? "#52716a" : "#fff6de" }
                GradientStop { position: 0.08; color: key.dark ? "#3b5d57" : "#f9edce" }
                GradientStop { position: 1; color: key.dark ? "#25423f" : "#e2cd9f" }
            }
            visible: !key.flatInk || key.visualFocus
        }
        Rectangle {
            anchors.fill: parent; radius: 5
            color: key.down ? "#22000000" : key.hovered ? (key.flatInk && !key.dark ? "#16002d23" : "#21ffffff") : "transparent"
        }
    }
}

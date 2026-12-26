pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: key
    property alias face: cap.face
    property color ink: "#eeeef9"
    property string glyph: ""
    property string hint: ""
    property alias corners: cap.corners
    property int size: 14
    property int glyphSize: 17
    property alias recessed: cap.recessed
    implicitWidth: Math.max(32, label.implicitWidth+20)
    implicitHeight: 32
    hoverEnabled: true
    activeFocusOnTab: true
    Accessible.name: hint || text
    ToolTip {
        visible: key.hovered && key.hint.length>0 && !key.down
        delay: 550
        background: PopupPanel { radius: 7; face: "#292934" }
        contentItem: Legend { text: key.hint; color: "#f5f3fb"; font.pixelSize: 13 }
    }
    background: KeyCap { id: cap; control: key; down: key.down }
    contentItem: Item {
        Row {
            id: label
            opacity: key.enabled ? 1 : 0.6
            anchors.centerIn: parent
            anchors.verticalCenterOffset: cap.travel
            spacing: 5
            Glyph { visible: key.glyph!==""; symbol: key.glyph; width: key.glyphSize; height: key.glyphSize; ink: key.ink; anchors.verticalCenter: parent.verticalCenter }
            Legend {
                visible: text!==""
                text: key.text; textFormat: Text.PlainText
                color: key.ink; font.bold: true; font.pixelSize: key.size
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}

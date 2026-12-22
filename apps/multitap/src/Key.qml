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
    implicitWidth: Math.max(32, label.implicitWidth+20)
    implicitHeight: 32
    hoverEnabled: true
    activeFocusOnTab: true
    Accessible.name: hint || text
    ToolTip.visible: hovered && hint.length>0 && !down
    ToolTip.text: hint
    ToolTip.delay: 550
    background: KeyCap { id: cap; control: key; down: key.down }
    contentItem: Item {
        Row {
            id: label
            opacity: key.enabled ? 1 : 0.6
            anchors.centerIn: parent
            anchors.verticalCenterOffset: cap.travel
            spacing: 5
            Glyph { visible: key.glyph!==""; symbol: key.glyph; width: 17; height: 18; ink: key.ink; anchors.verticalCenter: parent.verticalCenter }
            Legend {
                visible: text!==""
                text: key.text; textFormat: Text.PlainText
                color: key.ink; font.bold: true; font.pixelSize: key.size
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}

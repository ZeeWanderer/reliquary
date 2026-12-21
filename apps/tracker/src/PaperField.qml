import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    font.family: "Lato"; font.pixelSize: 16
    color: "#245671"; placeholderTextColor: "#8c7859"
    selectByMouse: true
    padding: 0; bottomPadding: 3
    background: Item {
        Rectangle {
            anchors.bottom: parent.bottom; width: parent.width; height: 1
            color: field.activeFocus ? "#486e76" : "#55779199"
        }
    }
}

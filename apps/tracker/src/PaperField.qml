import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

TextField {
    id: field
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    property bool ruled: true
    font.family: "Lato"; font.pixelSize: 16
    color: field.printingFinish.handwriting; placeholderTextColor: field.printingFinish.placeholder
    selectByMouse: true
    padding: 0; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 3
    background: Item {
        visible: field.ruled
        Rectangle {
            anchors.bottom: parent.bottom; width: parent.width; height: 1
            color: field.activeFocus ? field.printingFinish.heading : "#55779199"
        }
    }
}

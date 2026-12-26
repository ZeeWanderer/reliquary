pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Templates as T

// A paper slip inside the cabinet overlay, including over modal cards.
T.ToolTip {
    id: slip
    readonly property var paperFinish: parent?.Window.window?.paperFinish ?? Materials.builtin("classic").paper
    readonly property var printingFinish: parent?.Window.window?.printingFinish ?? Materials.builtin("classic").printing
    objectName: "cardHint"
    required property bool offered
    popupType: T.Popup.Item
    visible: offered && text.length > 0
    delay: 500
    margins: 9
    leftPadding: 20; rightPadding: 13; verticalPadding: 10
    implicitWidth: Math.min(348, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent && parent.mapToItem(null,0,0).y < height + 20 ? parent.height + 9 : -height - 9
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
    contentItem: Ink {
        text: slip.text; font.pixelSize: 14; font.bold: true; color: slip.printingFinish.menu
        wrapMode: Text.Wrap; maximumLineCount: 4
    }
    background: Item {
        Rectangle {
            anchors.fill: parent; anchors.topMargin: 3; anchors.bottomMargin: -3
            radius: 4; color: "#640d130e"
        }
        Rectangle {
            anchors.fill: parent; radius: 4; border.color: "#704c25"
            gradient: Gradient {
                GradientStop { position: 0; color: slip.paperFinish.hintTop }
                GradientStop { position: 0.85; color: slip.paperFinish.hint }
                GradientStop { position: 1; color: slip.paperFinish.hintBase }
            }
            Image { anchors.fill: parent; anchors.margins: 1; opacity: slip.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
            Rectangle { x: 9; y: 1; width: 1; height: parent.height-2; color: "#b5b45e44" }
            Rectangle { x: 12; y: 1; width: 1; height: parent.height-2; color: "#60b45e44" }
        }
    }
}

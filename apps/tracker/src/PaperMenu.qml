import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: menu
    popupType: Popup.Item
    width: 246
    padding: 6
    verticalPadding: 9
    margins: 9
    background: Item {
        Rectangle { anchors.fill: parent; anchors.topMargin: 5; anchors.bottomMargin: -5; radius: 5; color: "#660f1f19" }
        Rectangle {
            anchors.fill: parent; anchors.topMargin: 3; anchors.bottomMargin: -3
            radius: 4; color: "#cfb88b"; border.color: "#6b5130"
        }
        Rectangle {
            anchors.fill: parent; color: "#fcf1d3"; radius: 4; border.color: "#80663c"
            Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
            Rectangle { x: 28; y: 1; width: 1; height: parent.height-2; color: "#83ae533f" }
            Rectangle { x: 31; y: 1; width: 1; height: parent.height-2; color: "#49ae533f" }
        }
    }
}

import QtQuick
import QtQuick.Controls.Basic

MenuSeparator {
    padding: 0
    implicitHeight: visible ? 9 : 0
    contentItem: Item {
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width; height: 1; color: "#998d6943"
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick

PopoverButton {
    id: choice
    required property var scheme
    property bool picked: false
    Accessible.checkable: true
    Accessible.checked: picked
    focusPolicy: Qt.StrongFocus
    night: scheme.dark
    height: 29
    font.pixelSize: 13
    background: Rectangle {
        radius: 5
        border.color: choice.picked || choice.activeFocus ? choice.scheme.accent : choice.scheme.rule
        gradient: Gradient {
            GradientStop { position: 0; color: choice.picked ? choice.scheme.selection : choice.scheme.stock }
            GradientStop { position: 1; color: choice.picked ? choice.scheme.boardFoot : choice.scheme.board }
        }
        opacity: choice.hovered ? 0.85 : 1
        Rectangle {
            visible: choice.picked
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 2 }
            color: choice.scheme.accent
            width: Math.min(26,parent.width/3)
            radius: 1
            height: 2
        }
    }
    contentItem: Text {
        color: choice.scheme.accent
        font: choice.font
        text: choice.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}

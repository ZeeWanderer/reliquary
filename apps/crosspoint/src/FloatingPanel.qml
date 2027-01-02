pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

C.Popup {
    id: panel
    required property real anchorX
    parent: C.Overlay.overlay
    x: Math.round(Math.max(12, Math.min(anchorX, parent.width - width - 26)))
    y: 76
    padding: 14
    focus: true
    modal: true
    dim: false
    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside
    background: Item {
        Repeater {
            model: 6
            Rectangle {
                required property int index
                anchors.fill: parent
                anchors.margins: -index * 2
                anchors.verticalCenterOffset: 8
                anchors.topMargin: 8 - index * 2
                anchors.bottomMargin: -8 - index * 2
                radius: 10 + index * 2
                color: "#2103080a"
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: 10
            border.color: "#0c1115"
            color: "#191e22"
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                anchors.bottomMargin: 5
                radius: 9
                border.color: "#78848c"
                gradient: Gradient {
                    GradientStop {
                        position: 0
                        color: "#616c75"
                    }
                    GradientStop {
                        position: .04
                        color: "#465059"
                    }
                    GradientStop {
                        position: .96
                        color: "#323b42"
                    }
                    GradientStop {
                        position: 1
                        color: "#293138"
                    }
                }
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick

// One folded metal lip around the work area. Only the outside is rounded,
// so clipped pages can meet the aperture without a window-sized mask.
Item {
    id: frame
    required property var scheme
    required property color field
    property bool framed: true
    property bool showBar: true
    readonly property int inset: framed ? 9 : 0
    readonly property int foot: framed ? 12 : 0
    readonly property int rail: showBar ? (framed ? 50 : 46) : inset
    readonly property color alloy: Qt.tint(scheme.stock,
        Qt.rgba(scheme.boardFoot.r,scheme.boardFoot.g,scheme.boardFoot.b,0.30))
    anchors.fill: parent

    Rectangle {
        visible: frame.framed
        anchors.fill: parent
        radius: 15
        color: Qt.darker(frame.alloy,2.2)
        border.color: Qt.darker(frame.alloy,2.7)
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            anchors.bottomMargin: 4
            radius: 14
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.lighter(frame.alloy,1.17) }
                GradientStop { position: 0.16; color: frame.alloy }
                GradientStop { position: 0.98; color: Qt.darker(frame.alloy,1.12) }
                GradientStop { position: 1; color: Qt.darker(frame.alloy,1.33) }
            }
            border.color: frame.scheme.dark ? "#42ffffff" : "#9bffffff"
        }
        Rectangle {
            x: frame.inset-2
            y: frame.rail-2
            width: parent.width-2*x
            height: parent.height-y-frame.foot+3
            radius: 4
            color: frame.scheme.dark ? "#48ffffff" : "#adffffff"
            Rectangle {
                anchors.fill: parent
                anchors.bottomMargin: 1
                radius: 3
                color: Qt.darker(frame.alloy,1.85)
            }
        }
    }
    Rectangle {
        visible: frame.showBar
        x: frame.framed ? 2 : 0
        y: x
        width: parent.width-2*x
        height: frame.rail-2*y
        topLeftRadius: frame.framed ? 13 : 0
        topRightRadius: topLeftRadius
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.lighter(frame.alloy,1.08) }
            GradientStop { position: 0.38; color: frame.scheme.stock }
            GradientStop { position: 1; color: frame.alloy }
        }
        Rectangle {
            visible: !frame.framed
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: frame.scheme.rule
        }
    }
    Rectangle {
        objectName: "documentField"
        x: frame.inset
        y: frame.rail
        width: parent.width-2*x
        height: parent.height-y-frame.foot
        color: frame.field
    }
}

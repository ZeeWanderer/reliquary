pragma ComponentBehavior: Bound
import QtQuick

// Keep control landmarks in the same coordinate system as the vector artwork.
Item {
    id: shell
    required property bool held
    required property Session session
    required property int bank
    function label(button) {
        return session.format(button, session.edits[button]);
    }
    width: 690
    height: 494
    Image {
        x: 48
        y: -10
        width: 640
        height: 553
        source: "qrc:/pointer.svg"
        sourceSize.width: 1280
        mipmap: true
        smooth: true
    }
    Repeater {
        model: [["g8", 143, 154, 56], ["g7", 157, 171, 141], ["g6", 168, 246, 238],
                ["g5", 203, 260, 349], ["g4", 256, 291, 437]].concat(
                shell.bank === 3 ? [["scrollDown", 264, 116, 148], ["scrollUp", 235, 99, 54]]
                                 : [["g9", 311, 152, 148], ["g3", 251, 106, 54]])
        Item {
            id: mark
            required property var modelData
            readonly property string field: modelData[0]
            readonly property bool rightSide: field === "g9" || field === "g3" || shell.session.scrollInput(field)
            readonly property bool shift: shell.session.edits[field] === "shift"
            readonly property bool activeBank: shell.bank === Math.floor(shell.session.profile.mouseFields.indexOf(field) / 3)
            readonly property color tint: shift && shell.held ? "#ff9647" : activeBank || (shell.bank < 0 && shift) ? "#98f6dd" : "#d9dfde"
            readonly property real dx: 48 + modelData[1] - x
            readonly property real dy: modelData[2] - 10 - y
            x: rightSide ? 501 : 158
            y: modelData[3]
            Rectangle {
                transformOrigin: Item.Left
                y: -1
                rotation: Math.atan2(mark.dy, mark.dx) * 180 / Math.PI
                width: Math.hypot(mark.dx, mark.dy)
                height: 2
                antialiasing: true
                color: mark.tint
            }
            Rectangle {
                width: 11
                height: 11
                radius: 6
                color: mark.tint
                border.color: "#13222a"
                border.width: 2
                x: mark.dx - 5.5
                y: mark.dy - 5.5
            }
            Column {
                x: mark.rightSide ? 12 : -154
                width: mark.rightSide ? 168 : 146
                anchors.verticalCenter: parent.verticalCenter
                Ink {
                    width: parent.width
                    horizontalAlignment: mark.rightSide ? Text.AlignLeft : Text.AlignRight
                    text: shell.session.buttonName(mark.field)
                    font.pixelSize: 23
                    color: mark.tint
                    Help { text: shell.session.profile.mouseLocations[mark.field] ?? "" }
                }
                Ink {
                    width: parent.width
                    horizontalAlignment: mark.rightSide ? Text.AlignLeft : Text.AlignRight
                    text: shell.label(mark.field)
                    font.pixelSize: 21
                    color: mark.tint
                    Help { text: parent.truncated ? parent.text : "" }
                }
            }
        }
    }
}

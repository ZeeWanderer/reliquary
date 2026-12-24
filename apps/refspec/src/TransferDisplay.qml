pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Readout {
    id: lens
    required property string route
    required property string address
    required property string warning
    required property string progress
    required property string failure
    readonly property bool clipped: status.truncated || (endpoint.visible && endpoint.truncated)
    // Only the counters forwarded by the Git runner describe measurable work.
    // Each percentage belongs to one phase, never to the transfer as a whole.
    readonly property var counter: /^([^:]+):\s*(\d{1,3})%\s+\((\d+\/\d+)\)$/.exec(progress)
    readonly property int percent: counter ? Math.min(100,Number(counter[2])) : -1
    readonly property string summary: {
        if (!failure) return ""
        // Git can prefix a rejection with a destination or several progress lines.
        const lines=failure.trim().split(/[\r\n]+/).map(line=>line.trim())
        const reason=lines.find(line=>/^(?:fatal:|error:|!\s+\[)/i.test(line)) || lines[0]
        const end=reason.indexOf(". ")
        return end<0 ? reason : reason.slice(0,end+1)
    }
    backlight: failure || (warning && !progress) ? Readout.Amber : Readout.Mint
    illuminated: !!progress
    implicitHeight: 46
    Item {
        anchors.fill: parent
        anchors.leftMargin: 11; anchors.rightMargin: 11
        Label {
            id: status
            objectName: "transferStatus"
            anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 5 }
            height: 18; mono: true; font.pixelSize: 12; font.weight: Font.DemiBold
            color: lens.ink
            text: lens.summary || (lens.counter ? lens.counter[1]+"   "+lens.percent+"%" :
                  lens.progress || lens.warning || lens.route)
            elide: lens.warning || lens.failure ? Text.ElideRight : Text.ElideMiddle
        }
        Label {
            id: endpoint
            objectName: "transferAddress"
            anchors { left: parent.left; right: parent.right; top: status.bottom }
            height: 17; mono: true; font.pixelSize: 11; color: lens.ink
            elide: Text.ElideMiddle
            visible: !lens.counter
            text: lens.progress ? lens.route : lens.address || lens.route
        }
        RowLayout {
            anchors { left: parent.left; right: parent.right; top: status.bottom }
            visible: !!lens.counter
            height: 17; spacing: 9
            RowLayout {
                objectName: "transferMeter"
                Layout.fillWidth: true; spacing: 2
                Repeater {
                    model: lens.counter ? 25 : 0
                    Rectangle {
                        required property int index
                        implicitHeight: 6; Layout.fillWidth: true
                        color: (index+1)*4<=lens.percent ? lens.ink : Qt.lighter(lens.glass,1.4)
                    }
                }
            }
            Label {
                mono: true; font.pixelSize: 11; color: lens.ink
                text: lens.counter ? lens.counter[3] : ""
            }
        }
        HoverHandler { id: hover }
        Tip {
            shown: hover.hovered && lens.clipped
            text: status.text; detail: endpoint.visible ? endpoint.text : ""
        }
    }
}

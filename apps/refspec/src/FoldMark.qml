pragma ComponentBehavior: Bound
import QtQuick

// The marks share the glass with the line numbers. Only the gutter handles
// clicks, leaving the text, selection and hunk menu available on the strip.
Item {
    id: mark
    required property var pane
    required property var gap
    property var line
    readonly property bool bracket: !gap
    readonly property int gapId: gap?.id ?? line?.contextId ?? -1
    readonly property string problem: pane.failedGap===gapId ? pane.foldProblem : ""
    readonly property int divide: pane.paired ? Math.round(width*pane.ratio) : width
    readonly property string count: gap?.count<0 ? "Following lines" :
            gap?.count===1 ? "1 unchanged line" : (gap?.count ?? 0)+" unchanged lines"
    Rectangle {
        visible: !mark.bracket
        anchors.fill: parent
        color: "#1c3040"
        Rectangle { width: parent.width; height: 1; color: "#304a5e" }
        Rectangle { width: parent.width; height: 1; y:parent.height-1; color: "#12212b" }
        Label {
            id: summary
            x: 77; width: Math.min(Math.max(108,implicitWidth),Math.max(0,mark.divide-x-10))
            height: parent.height; font.pixelSize: 12; font.weight: Font.DemiBold
            text: mark.problem || mark.count
            color: mark.problem ? "#ffb399" : "#c2dded"
        }
        Label {
            id: range
            x: summary.x+summary.width+26; height: parent.height
            width: Math.max(0,mark.divide-x-10)
            mono: true; font.pixelSize: 12; color: "#89b3cf"
            text: (mark.gap?.range || "")+(mark.pane.paired ? "" : "   "+(mark.gap?.scope || ""))
            Rectangle {
                visible: !!mark.gap?.range && range.width>0
                x: -13; width: 1; height: 13; anchors.verticalCenter: parent.verticalCenter; color: "#466378"
            }
        }
        Label {
            visible: mark.pane.paired; x: mark.divide+77
            width: Math.max(0,parent.width-x-28); height: parent.height
            text: mark.gap?.scope || ""; mono: true; font.pixelSize: 12; color: "#93acbd"
        }
    }
    Rectangle {
        visible: mark.bracket
        x: 16; width: 1; y: mark.line?.beginContext ? 22 : 0
        height: Math.max(0,parent.height-y-(mark.line?.endContext ? 11 : 0))
        color: "#557990"
        Rectangle { visible: !!mark.line?.endContext && !mark.line?.beginContext; width: 6; height: 1; y:parent.height-1; color:parent.color }
    }
    Row {
        height: parent.height
        Repeater {
            model: mark.gap?.directions ?? (mark.line?.beginContext ? ["close"] : [])
            delegate: MouseArea {
                id: arrow
                required property string modelData
                objectName: "fold-"+modelData+"-"+mark.gapId
                width: 32; height: Math.min(26,mark.height)
                hoverEnabled: true
                enabled: !mark.pane.foldBusy && !mark.pane.loading
                cursorShape: Qt.PointingHandCursor
                readonly property int amount: mark.gap?.count<0 ? mark.gap.step :
                    Math.min(mark.gap?.step ?? 0,mark.gap?.count ?? 0)
                readonly property string hint: modelData==="close" ? "Fold these lines" :
                    "Show "+amount+" unchanged "+(amount===1 ? "line" : "lines")+
                    (modelData==="both" ? "" : modelData==="up" ? " above" : " below")
                function activate() { if (enabled) mark.pane.fold(mark.gapId,modelData) }
                onClicked: activate()
                Accessible.role: Accessible.Button
                Accessible.name: hint
                Accessible.onPressAction: activate()
                KeySymbol {
                    anchors.centerIn: parent
                    ink: arrow.pressed ? "#60b5eb" : arrow.containsMouse ? "#ffffff" : "#9cdaff"
                    glyph: "fold-"+arrow.modelData; weight: 1.8
                }
                Tip { shown: arrow.containsMouse; text: arrow.hint; detail: mark.problem || mark.gap?.range || "" }
            }
        }
    }
}

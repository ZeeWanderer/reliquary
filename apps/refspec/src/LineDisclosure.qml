pragma ComponentBehavior: Bound
import QtQuick

// A painted annotation on the same glass as the gutter. Keep it at the
// start of the line so opening the record leaves Collapse under the cursor.
Row {
    id: strip
    required property var line
    required property int part
    signal requested(int next)
    readonly property int count: line?.parts?.length || 0
    readonly property bool open: part>=0 && part<count
    clip: true
    spacing: 4
    component Mark: MouseArea {
        id: mark
        required property string glyph
        required property string description
        required property int target
        property string caption: ""
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        width: 24+title.implicitWidth; height: 23
        readonly property color ink: pressed ? "#77bde6" : containsMouse ? "#ffffff" : "#9bd5f7"
        KeySymbol {
            anchors.verticalCenter: parent.verticalCenter
            glyph: mark.glyph; ink: mark.ink
        }
        Label {
            id: title
            x: 22; height: parent.height
            text: mark.caption; color: mark.ink; font.pixelSize: 12; font.bold: true
        }
        onClicked: strip.requested(target)
        Accessible.role: Accessible.Button
        Accessible.name: description
        Accessible.onPressAction: strip.requested(target)
        Tip { shown: containsMouse; text: mark.description }
    }
    Mark {
        objectName: "showLine-"+strip.line?.ordinal
        glyph: strip.open ? "fold-close" : "fold-both"
        caption: strip.open ? "Collapse line" : "Expand line"
        description: strip.open ? caption : strip.line?.start ? "Excerpt around the first edit · "+caption : caption
        target: {
            if (strip.open) return -1
            // Start with the part containing the edit even if it is
            // several screens (or several parts) into the record.
            let i=0
            while (i+1<strip.count && strip.line.parts[i+1].start<=strip.line.focus) ++i
            return i
        }
    }
    Mark {
        visible: strip.open && strip.count>1
        enabled: strip.part>0; opacity: enabled ? 1 : 0.35
        glyph: "prev"; description: "Previous part of this line"; target: strip.part-1
    }
    Label {
        height: 23; font.pixelSize: 12; mono: true; color: "#b2c4cf"
        text: strip.open ? (strip.count>1 ? "Part "+(strip.part+1)+" / "+strip.count : "") :
              strip.line?.start ? "Excerpt near edit" : "First "+(strip.line?.end ?? 0)+" characters"
    }
    Mark {
        visible: strip.open && strip.count>1
        enabled: strip.part+1<strip.count; opacity: enabled ? 1 : 0.35
        glyph: "next"; description: "Next part of this line"; target: strip.part+1
    }
}

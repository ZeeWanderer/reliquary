pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials

Rectangle {
    id: review
    required property var pane
    readonly property var media: pane.source.media
    readonly property var sides: media.sides || []
    readonly property bool paired: sides.length===2 && !sides[0].absent && !sides[1].absent
    readonly property int count: paired ? 2 : 1
    readonly property int size: Math.max(sides[0]?.size || 0,sides[1]?.size || 0)
    readonly property var before: sides[0]?.size ? new Uint8Array(sides[0].bytes) : []
    readonly property var after: sides[1]?.size ? new Uint8Array(sides[1].bytes) : []
    readonly property int line: Math.ceil(metrics.height)+6
    readonly property bool holding: rail.scrolling
    readonly property real unit: metrics.advanceWidth
    readonly property int gutter: Math.ceil(8*unit)+8
    readonly property int available: Math.max(0,Math.floor((width-rail.trackWidth)/count))
    readonly property real space: (available-gutter-24)/unit
    // At the smallest split and largest type, share one address between
    // the two values so a changed byte is always visible on both sides.
    readonly property bool sharedOffset: paired && space<5
    readonly property int stride: space>=139 ? 32 : space>=71 ? 16 : space>=28 ? 8 : space>=14 ? 4 : 2
    readonly property int hexWidth: Math.ceil((3*stride+Math.floor((stride-1)/4)-1)*unit)
    readonly property bool ascii: stride>=4 && space>=stride*4.25+2
    readonly property int column: sharedOffset ? available : Math.min(available,
        gutter+hexWidth+24+(ascii ? Math.ceil((stride+2)*unit) : 0))
    readonly property int start: Math.max(0,Math.floor((width-rail.trackWidth-count*column)/2))
    readonly property int addressX: sharedOffset ? column-Math.round(3*unit) : 8
    function dataX(index) {
        if (!sharedOffset) return gutter
        return index ? column-hexWidth-8 : 8
    }
    color: "#101518"
    clip: true

    TextMetrics {
        id: metrics
        font.family: Materials.codeFont
        font.pixelSize: review.pane.work.prefs.fontSize || 13
        text: "0"
    }
    function sideIndex(i) { return paired || !sides[0]?.absent ? i : 1 }
    function hex(value) { return value.toString(16).padStart(2,"0").toUpperCase() }
    function gap(i) { return i===0 ? "" : i%4===0 ? "\u00a0\u00a0" : " " }
    readonly property string ruler: Array.from({length:stride},(_,i)=>gap(i)+hex(i)).join("")
    // Format just the visible offsets. Only generated hex enters styled text.
    // The character column is always plain text, including '<' and '&'.
    function format(side,offset) {
        const bytes=side ? after : before, other=side ? before : after
        const end=Math.min(bytes.length,offset+stride)
        let digits="", chars="", marking=false, changed=false
        for (let p=offset;p<end;++p) {
            const b=bytes[p], different=paired && b!==other[p]
            if (marking && !different) digits+="</b></font>"
            digits+=gap(p-offset)
            if (different && !marking) digits+=side ? "<font color='#95efd0'><b>" : "<font color='#ffb19c'><b>"
            marking=different
            changed=changed || different
            digits+=hex(b)
            chars+=b>=32 && b<127 ? String.fromCharCode(b) : "·"
        }
        if (marking) digits+="</b></font>"
        return {digits,chars,changed}
    }
    component Ink: Label {
        font: metrics.font
        height: review.line
        color: "#92a6b0"
    }
    Rectangle {
        id: heading
        width: parent.width; height: review.line+32; color: "#1c252b"
        Repeater {
            model: review.count
            delegate: Item {
                required property int index
                readonly property int side: review.sideIndex(index)
                readonly property var file: review.sides[side]
                x: review.start+index*review.column
                width: review.column; height: heading.height
                Label {
                    objectName: "byteTitle-"+parent.side
                    anchors.left: parent.left; anchors.leftMargin: 8
                    anchors.right: info.left; anchors.rightMargin: 6
                    height: 32; font.bold: true
                    color: parent.side ? "#8fdfc0" : "#ffb294"
                    text: parent.side ? "+  "+review.pane.rightName : "−  "+review.pane.leftName
                }
                Label {
                    id: info
                    anchors.right: parent.right; anchors.rightMargin: 12
                    height: 32; font.pixelSize: 12
                    readonly property string type: parent.file?.mime || ""
                    text: (parent.width>410 ? (type==="application/octet-stream" ? "Binary" : type)+"    " : "")+
                          Number(parent.file?.size || 0).toLocaleString(Qt.locale(),"f",0)+" B"
                }
                Ink { visible: !review.sharedOffset || !parent.index; x: review.addressX; y: 32; text: "Offset" }
                Ink { x: review.dataX(parent.index); y: 32; text: review.ruler }
                Ink { x: review.gutter+review.hexWidth+Math.round(2*review.unit); y: 32; visible: review.ascii; text: "ASCII" }
            }
        }
    }
    ListView {
        id: rows
        objectName: "byteRows"
        anchors { top: heading.bottom; bottom: parent.bottom; left: parent.left; right: parent.right }
        clip: true; boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        model: Math.ceil(review.size/review.stride)
        delegate: Item {
            id: row
            required property int index
            readonly property int offset: index*review.stride
            width: rows.width; height: review.line
            Repeater {
                model: review.count
                delegate: Rectangle {
                    id: part
                    required property int index
                    readonly property int side: review.sideIndex(index)
                    readonly property var dataRow: review.format(side,row.offset)
                    x: review.start+index*review.column
                    width: review.column; height: review.line
                    color: dataRow.changed ? (side ? "#17362e" : "#3b2827") : row.index%2 ? "#151c20" : "#12181b"
                    Ink { visible: !review.sharedOffset; x: 8; text: row.offset.toString(16).padStart(6,"0").toUpperCase() }
                    Ink {
                        objectName: "hex-"+part.side+"-"+row.offset
                        x: review.dataX(part.index); textFormat: Text.StyledText
                        color: "#cdd6dc"; text: part.dataRow.digits
                    }
                    Ink {
                        objectName: "ascii-"+part.side+"-"+row.offset
                        visible: review.ascii
                        x: review.gutter+review.hexWidth+Math.round(2*review.unit)
                        text: part.dataRow.chars
                    }
                }
            }
            Rectangle {
                visible: review.sharedOffset
                x: review.start+review.addressX-8
                width: Math.ceil(6*review.unit)+16; height: review.line
                color: row.index%2 ? "#151c20" : "#12181b"
                Ink { x: 8; text: row.offset.toString(16).padStart(6,"0").toUpperCase() }
            }
        }
    }
    Rail { id: rail; view: rows }
    Repeater {
        model: review.count+1
        delegate: Rectangle {
            required property int index
            visible: !review.sharedOffset || index!==1
            x: review.start+index*review.column; width: 1; height: review.height
            color: "#313c42"
        }
    }
    // The number of rows can change on resize or when the other side appears.
    // Position after that model change, preserving the top byte across resizes.
    property int shownStride: 0
    property int pendingOffset: -1
    function reveal() {
        const context=Math.max(0,Math.min(2,Math.floor(rows.height/line)-1))
        const index=pendingOffset>=0 ? Math.floor(pendingOffset/stride)
                                    : Math.max(0,Math.floor((media.firstChange || 0)/stride)-context)
        rows.positionViewAtIndex(index,ListView.Beginning)
        shownStride=stride
        pendingOffset=-1
    }
    onStrideChanged: if (shownStride && pendingOffset<0) {
        pendingOffset=Math.max(0,Math.floor((rows.contentY-rows.originY)/line)*shownStride)
        Qt.callLater(reveal)
    }
    onMediaChanged: { shownStride=0; pendingOffset=-1; Qt.callLater(reveal) }
    Component.onCompleted: Qt.callLater(reveal)
}

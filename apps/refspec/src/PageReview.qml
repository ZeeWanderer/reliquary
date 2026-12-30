pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Refspec.Preview 1.0
import "Materials.js" as Materials

// File offsets are private to the rail. The reader extends both edges to
// logical lines, then keeps the top character fixed across asynchronous reads.
ColumnLayout {
    id: review
    objectName: "pagedReview"
    required property var pane
    property int side: 0
    readonly property var inputs: reader.media.inputs || []
    readonly property real bytes: inputs[side]?.size || 0
    readonly property bool holding: rail.scrolling || body.selectedText.length>0
    property bool loading: false
    property string problem: ""
    property var blocks: []
    property real center: 0
    property int radius: 2
    property real at: 0
    property bool lookingUpLine: false
    property bool incomplete: false
    readonly property bool colors: pane.options.colors!==false
    readonly property bool marks: !!pane.options.marks
    onColorsChanged: if (initialized) load(at,true)
    onMarksChanged: if (initialized) reader.attach(body.textDocument,marks)
    property bool initialized: false
    spacing: 0
    function selectSide(index) {
        rail.stop()
        side=index
        blocks=[]
        radius=2
        scroll.contentX=0
        body.text=""
        at=0
        pane.block=pane.hunk=0
        seek(0)
    }
    function reset() {
        if (initialized && reader.media.inputs?.length) selectSide(reader.media.inputs.length-1)
    }
    Component.onCompleted: { initialized=true; reset() }
    // This callback must die with the loader on a fast file switch.
    Timer { id: relayout; interval: 0; onTriggered: review.locate() }
    function seek(offset) {
        rail.stop()
        load(Math.min(bytes,Math.max(0,Math.floor(offset))),false)
    }
    function gotoLine(line,old) {
        rail.stop()
        load(0,false,line,old)
    }
    // Sample at the same inset used when positioning a requested line.
    // Counting the top padding twice would pick the preceding row on refill.
    function topCharacter() { return body.positionAt(0,Math.max(0,scroll.contentY+1)) }
    function rewrap(value) {
        rail.stop()
        const pin=topCharacter()
        pane.wrap=value
        scroll.contentX=0
        scroll.contentY=Math.min(rail.travel,body.positionToRectangle(pin).y)
    }
    function load(offset,preserve,line=0,old=false) {
        problem=""
        loading=true
        lookingUpLine=line>0
        // Keep the current side and its viewport until lookup succeeds.
        const target=lookingUpLine && inputs.length===2 ? (old ? 0 : 1) : side
        reader.load(target,offset,radius,preserve,line,old,pane.title,pane.options)
    }
    function preceding(list,offset) {
        let lo=0, hi=list.length
        while (lo<hi) {
            const mid=(lo+hi)>>1
            if (list[mid]<=offset) lo=mid+1
            else hi=mid
        }
        return Math.max(0,lo-1)
    }
    function locate() {
        if (!blocks.length || loading) return
        const pos=topCharacter()
        const cell=blocks.find(b=>pos<b.limit) || blocks[blocks.length-1]
        const bottom=scroll.contentY>=rail.travel-0.5
        const last=blocks[blocks.length-1]
        const column=Math.max(0,pos-cell.first)
        at=bottom && last.end===bytes ? bytes :
            cell.byteStart+(cell.hex ? Math.floor(column/3) : reader.byteOffset(cell.index,column))
        if (problem || body.selectedText.length) return
        // An End seek often leaves less than one screen above the last
        // viewport. Do not shift its line wrap by fetching an earlier block.
        if (bottom && last.end===bytes && rail.travel>0) return
        const earlier=blocks[0].start>0 && scroll.contentY<scroll.height
        const later=last.end<bytes && scroll.contentY>=rail.travel-scroll.height
        if ((earlier && cell.start<center) || (later && cell.start>center)) {
            load(cell.start,true)
        } else if (radius<32 && scroll.height>0 && (earlier || later) && cell.start===center) {
            radius*=2
            load(center,true)
        }
    }
    PageReader {
        id: reader
        media: review.pane.source.media
        onMediaChanged: if (review.initialized) review.reset()
        onFailed: message=>{
            review.loading=false
            if (review.lookingUpLine && review.blocks.length) review.pane.locate(message)
            else review.problem=message
        }
        onLoaded: (page,preserve)=>{
            // Keep the same character at the same screen height on refill.
            const pinEnd=preserve && review.at===review.bytes
            const pos=preserve ? review.topCharacter() : 0
            const prior=review.blocks.find(b=>pos<b.limit)
            const inset=preserve ? scroll.contentY-body.positionToRectangle(pos).y : 0
            let text="", cursor=0
            const blocks=[]
            for (const chunk of page.chunks) {
                if (text && (chunk.hex || blocks[blocks.length-1].hex)) text+="\n"
                const first=text.length
                if (preserve && prior) {
                    if (prior.start===chunk.start) cursor=first+pos-prior.first
                    // The leading block can gain a prefix on an upward
                    // refill. Its end is stable, in decoded positions too.
                    else if (prior.end===chunk.end) cursor=first+chunk.text.length-(prior.limit-pos)
                }
                if (!preserve && chunk.start===page.center) cursor=first+chunk.cursor
                text+=chunk.text
                blocks.push({index:blocks.length,start:chunk.start,end:chunk.end,byteStart:chunk.byteStart,
                             hex:chunk.hex,first:first,limit:text.length})
            }
            review.side=page.side
            review.center=page.center
            review.incomplete=page.incomplete
            if (!preserve && review.pane.pagedDiff) {
                review.pane.block=review.preceding(review.pane.blocks,page.offset)
                review.pane.hunk=review.preceding(review.pane.hunks,page.offset)
            }
            review.blocks=blocks
            body.text=text
            reader.attach(body.textDocument,review.marks)
            if (!preserve) scroll.contentX=0
            const y=body.positionToRectangle(Math.min(body.length,cursor)).y+inset
            scroll.contentY=pinEnd || (!preserve && page.offset===page.size) ? rail.travel : Math.max(0,Math.min(rail.travel,y))
            review.loading=false
            review.locate()
        }
    }
    Rectangle {
        visible: review.inputs.length===2 || review.problem.length>0
        Layout.fillWidth: true
        implicitHeight: 33
        color: "#20262b"
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
            Key {
                objectName: "pageSide"
                visible: review.inputs.length===2
                Layout.preferredWidth: 84
                legendLight: Readout.White
                text: review.side ? "After" : "Before"
                hint: review.side ? "Show previous version" : "Show new version"
                onClicked: review.selectSide(1-review.side)
            }
            Label {
                Layout.fillWidth: true
                text: review.problem || (review.side ? review.pane.rightName : review.pane.leftName)
                color: review.problem ? "#ffb399" : review.side ? "#8fdfc0" : "#ffb294"
                font.bold: true
            }
        }
    }
    Item {
        Layout.fillWidth: true; Layout.fillHeight: true
        Flickable {
            id: scroll
            objectName: "pageViewport"
            anchors.fill: parent
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: body.height+12+(across.visible ? across.height : 0)
            contentWidth: Math.max(width,body.contentWidth+rail.trackWidth+20)
            T.ScrollBar.horizontal: T.ScrollBar {
                id: across
                visible: scroll.contentWidth>scroll.width
                implicitHeight: background.implicitHeight
                padding: 2; rightPadding: 2+rail.trackWidth
                hoverEnabled: true
                minimumSize: Math.min(1,26/Math.max(1,availableWidth))
                contentItem: ScrollGrip { horizontal: true; pressed: across.pressed; hovered: across.hovered }
                background: ScrollWell {}
            }
            onContentYChanged: review.locate()
            onHeightChanged: relayout.restart()
            onWidthChanged: relayout.restart()
            TextEdit {
                id: body
                objectName: "pagedText"
                x: 10; y: 6; width: Math.max(1,scroll.width-rail.trackWidth-20)
                textFormat: TextEdit.PlainText; readOnly: true; selectByMouse: true
                color: "#d2d8de"; selectionColor: "#986321"; selectedTextColor: "white"
                font.family: review.pane.work.prefs.codeFont || Materials.codeFont
                font.pixelSize: review.pane.work.prefs.fontSize || 13
                // One unterminated record may span many windows. Keep a
                // vertical scrolling path to its continuation in that case.
                wrapMode: review.pane.wrap || review.incomplete ? TextEdit.WrapAnywhere : TextEdit.NoWrap
                onSelectedTextChanged: if (!selectedText.length) relayout.restart()
                Keys.onPressed: event=>{
                    if (event.key===Qt.Key_Home) review.seek(0)
                    else if (event.key===Qt.Key_End) review.seek(review.bytes)
                    else if (event.key===Qt.Key_PageUp || event.key===Qt.Key_PageDown)
                        rail.seek(rail.offset+(event.key===Qt.Key_PageUp ? -1 : 1)*scroll.height*0.9)
                    else return
                    event.accepted=true
                }
            }
        }
        Rail {
            id: rail
            view: scroll; estimatedExtent: true
            objectName: "pageRail"
            mapping: QtObject {
                readonly property real position: review.at/Math.max(1,review.bytes)
                readonly property real size: Math.min(1,body.length*scroll.height/
                    (Math.max(1,body.height)*Math.max(1,review.bytes)))
                function seek(fraction) { review.seek(fraction*review.bytes) }
            }
        }
    }
}

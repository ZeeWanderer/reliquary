pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Refspec.Preview 1.0
import "Materials.js" as Materials

// The rail addresses the source in bytes. Only the current window has a
// pixel extent, so a long wrapped record cannot distort a distant seek.
ColumnLayout {
    id: review
    objectName: "pagedReview"
    required property var pane
    property int side: 0
    readonly property var inputs: reader.media.inputs || []
    readonly property real bytes: inputs[side]?.size || 0
    readonly property bool holding: rail.scrolling || body.selectedText.length>0 || jump.activeFocus
    property bool loading: false
    property string problem: ""
    property var blocks: []
    property real center: 0
    property int radius: 2
    property real at: 0
    property bool hex: false
    property bool initialized: false
    spacing: 0
    function selectSide(index) {
        rail.stop()
        side=index
        blocks=[]
        radius=2
        body.text=""
        at=0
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
    function load(offset,preserve) {
        problem=""
        loading=true
        reader.load(side,offset,radius,preserve)
    }
    function locate() {
        if (!blocks.length || loading) return
        const pos=body.positionAt(0,Math.max(0,scroll.contentY-body.y+1))
        const cell=blocks.find(b=>pos<b.limit) || blocks[blocks.length-1]
        const bottom=scroll.contentY>=rail.travel-0.5
        const last=blocks[blocks.length-1]
        hex=cell.hex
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
        onFailed: message=>{ review.problem=message; review.loading=false }
        onLoaded: (page,preserve)=>{
            // Keep the same character at the same screen height on refill.
            const pinEnd=preserve && review.at===review.bytes
            const pos=preserve ? body.positionAt(0,Math.max(0,scroll.contentY-body.y+1)) : 0
            const prior=review.blocks.find(b=>pos<b.limit)
            const inset=preserve ? scroll.contentY-body.positionToRectangle(pos).y : 0
            let text="", cursor=0
            const blocks=[]
            for (const chunk of page.chunks) {
                if (text && (chunk.hex || blocks[blocks.length-1].hex)) text+="\n"
                const first=text.length
                if (preserve && prior && prior.start===chunk.start) cursor=first+pos-prior.first
                if (!preserve && chunk.start===page.center) cursor=first+chunk.cursor
                text+=chunk.text
                blocks.push({index:blocks.length,start:chunk.start,end:chunk.end,byteStart:chunk.byteStart,
                             hex:chunk.hex,first:first,limit:text.length})
            }
            review.center=page.center
            review.blocks=blocks
            body.text=text
            const y=body.positionToRectangle(Math.min(body.length,cursor)).y+inset
            scroll.contentY=pinEnd || (!preserve && page.offset===page.size) ? rail.travel : Math.max(0,Math.min(rail.travel,y))
            review.loading=false
            review.locate()
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.margins: 6
        spacing: 4
        Key {
            objectName: "pageSide"
            visible: review.inputs.length===2
            Layout.preferredWidth: 84
            legendLight: Readout.White
            text: review.side ? "After" : "Before"
            hint: review.side ? "Show previous version" : "Show new version"
            onClicked: review.selectSide(1-review.side)
        }
        Readout {
            id: range
            Layout.preferredHeight: 29; Layout.fillWidth: true; Layout.minimumWidth: 55
            backlight: review.problem ? Readout.Red : Readout.Mint
            Label {
                anchors.fill: parent; anchors.margins: 4
                horizontalAlignment: Text.AlignHCenter
                mono: true; font.pixelSize: 12; color: range.ink; elide: Text.ElideMiddle
                text: review.problem || (review.loading ? "Reading…" :
                    (review.hex ? "Hex   " : "Byte   ")+review.at+" / "+review.bytes)
            }
            HoverHandler { id: hover }
            Tip { shown: hover.hovered; text: review.problem || "Byte offset and size · "+review.bytes+" bytes" }
        }
        Key { symbol: "firstChange"; hint: "Beginning"; onClicked: review.seek(0) }
        Field {
            id: jump
            objectName: "byteOffset"
            search: false
            Layout.preferredWidth: Math.min(144,review.width/5)
            placeholderText: "Go to byte"
            validator: RegularExpressionValidator { regularExpression: /[0-9]{1,16}/ }
            onAccepted: { review.seek(Number(text)); text=""; body.forceActiveFocus() }
        }
        Key { objectName: "pageEnd"; symbol: "lastChange"; hint: "End"; onClicked: review.seek(review.bytes) }
        Key {
            objectName: "openOriginal"
            visible: review.pane.editOriginal && review.width>=480
            blocked: review.pane.loading || review.pane.work.writing
            symbol: "external"; hint: "Open in editor"; hintDetail: review.pane.title
            onClicked: review.pane.work.launch("editor",review.pane.entry.name)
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
            contentHeight: body.height+12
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
                wrapMode: TextEdit.WrapAnywhere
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
            mapping: QtObject {
                readonly property real position: review.at/Math.max(1,review.bytes)
                readonly property real size: Math.min(1,body.length*scroll.height/
                    (Math.max(1,body.height)*Math.max(1,review.bytes)))
                function seek(fraction) { review.seek(fraction*review.bytes) }
            }
        }
    }
}

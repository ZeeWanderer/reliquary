pragma ComponentBehavior: Bound
import QtQuick
import "Commands.js" as Commands
import "Materials.js" as Materials
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Layouts
import Refspec.Preview 1.0
import QtQuick.Dialogs
import QtQuick.Controls.Basic as Controls

Panel {
    id: view
    required property var source
    required property string title
    required property string leftName
    required property string rightName
    required property var work
    property bool compactReview: false
    property string fileAction: ""
    signal fileRequested()
    property bool localControls: false
    property bool stageable: false
    property bool staged: false
    property bool expanded: false
    property bool sideBySide: work.prefs.split ?? true
    readonly property bool paired: sideBySide && width>=640
    property real ratio: work.prefs.splitRatio ?? 0.5
    readonly property var options: work.diffOptions
    readonly property int contextLines: options.contextLines || 3
    readonly property bool mediaPreview: !!source.media?.type
    readonly property bool paged: source.media?.type==="paged"
    readonly property bool pagedDiff: paged && !!source.media.diff
    readonly property var pageView: paged ? media.item : null
    readonly property var entry: source.files[source.file] || ({})
    property int filePosition: source.file
    property int fileTotal: source.files.length
    readonly property string fileKind: ({"?":"Untracked",A:"Added",D:"Deleted",M:"Modified",
                                         R:"Renamed",T:"Type change",C:"Copied","=":"Unchanged"})[entry.status] || ""
    readonly property string readError: source===work ? work.previewError : source.error
    readonly property bool limited: !!source.previewLimit
    readonly property bool editOriginal: (limited || paged) && localControls && !staged && !!entry.name && entry.status!=="D"
    // A partial action must never enlarge its scope just because a text
    // comparison was filtered, failed or hit a limit.
    readonly property bool wholeFile: localControls && !!entry.path && !entry.conflict &&
                                      (!stageable || (mediaPreview && !paged)) && !readError
    readonly property bool filtered: (!mediaPreview || pagedDiff) && (!!options.ignoreSpaces || !!options.ignoreCR)
    readonly property bool loading: source.busy
    readonly property bool localPatch: source===work && work.section==="changes" &&
                                       work.files[work.file]?.status!=="?"
    readonly property bool canApply: stageable && !mediaPreview && !filtered && !loading && !work.writing
    readonly property var rows: paired ? reader.split : reader.lines
    readonly property var gaps: positions.folds || ({})
    readonly property var tail: gaps[source.lines.length]
    readonly property bool foldBusy: reader.busy
    property int failedGap: -1
    property string foldProblem: ""
    property var folding: null
    function fold(id,direction) {
        if (loading || reader.busy || work.writing) return
        failedGap=-1
        rail.stop()
        reader.reveal(id,direction,options)
    }
    FoldReader {
        id: reader
        input: view.source.comparison
        onInputChanged: view.failedGap=-1
        onRestyleRequested: {
            view.pending=null
            reader.reveal(-1,"restyle",view.options)
        }
        onFailed: (id,message)=>{ view.failedGap=id; view.foldProblem=message }
        onReplacing: id=>{
            const a=view.anchor(true)
            a.fold=id
            const r=view.range
            if (r) {
                a.begin=view.first(view.rows[r.first])
                a.end=view.first(view.rows[r.last])
            }
            view.folding=a
        }
        onReplaced: {
            const a=view.folding
            view.folding=null
            view.markedRow=view.visibleIndex(a.mark)
            if (view.range) {
                const lo=view.visibleIndex(a.begin), hi=view.visibleIndex(a.end)
                view.range=lo<0 || hi<lo ? null : Object.assign({},view.range,{first:lo,last:hi})
            }
            if (view.chosen.some(n=>n<0))
                view.chosen=view.chosen.filter(n=>n>=0 || reader.position(n,0,false)>=0)
            if (view.startLine<0 && reader.position(view.startLine,0,false)<0) view.startLine=null
            view.restoreAnchor(a)
        }
    }
    readonly property bool keys: visible && !!title && !loading && !Window.window?.popup
    property bool wrap: true
    property int block: 0
    property int hunk: 0
    readonly property bool reviewHeld: reader.busy || !!media.item?.holding || chosen.length>0 || !!range || saveDialog.visible || rail.scrolling || fileKey.pressed || applyKey.pressed
    property var chosen: []
    readonly property var selected: new Set(chosen)
    property var range: null
    // A delegate may be recycled while its line is open. Keep disclosure
    // with this comparison and address it by the original Git ordinal.
    property var openLines: ({})
    function segment(line) { return line?.parts?.[openLines[line.ordinal]] }
    function showPart(line,part) {
        rail.stop()
        range=null
        const next=Object.assign({},openLines)
        if (part<0) delete next[line.ordinal]
        else next[line.ordinal]=part
        openLines=next
        code.contentX=0
    }
    readonly property int expandedColumns: {
        if (wrap) return 0
        let width=0
        for (const id in openLines) {
            const line=reader.lines[reader.position(Number(id),0,false)]
            const part=segment(line)
            if (!part) continue
            const end=line.parts[openLines[id]+1]?.start ?? line.line.length
            width=Math.max(width,end-part.start+(line.line.slice(part.start,end).split("\t").length-1)*3)
        }
        return width
    }
    property bool workingComparison: false
    readonly property bool historical: !workingComparison && source!==work && !!title && !loading && source.file>=0
    function savePatch(hunk=-1,lines=[]) {
        saveDialog.hunk=hunk
        saveDialog.lines=lines.slice()
        saveDialog.expected=source.patchTarget()
        saveDialog.open()
    }
    FileDialog {
        id: saveDialog
        objectName: "saveFilePatch"
        property int hunk: -1
        property var lines: []
        property var expected
        fileMode: FileDialog.SaveFile
        title: "Save file patch"
        defaultSuffix: "patch"
        nameFilters: ["Git patch (*.patch *.diff)"]
        onAccepted: {
            if (view.source===view.work) view.work.exportPatch(expected,selectedFile,hunk,lines)
            else view.source.exportPatch(expected,selectedFile)
        }
    }
    property var startLine: null
    property bool startLeft: false
    onTitleChanged: { pending=null; rail?.stop() }
    onRatioChanged: rail?.stop()
    onWrapChanged: rail?.stop()
    property var pending: null
    property int markedRow: -1
    function part(row,old) { return paired ? (old ? row.before : row.after) : row }
    function first(row) { return paired ? row?.before || row?.after : row }
    function visibleIndex(line) {
        return line ? reader.position(line.ordinal,line.pair,paired) : -1
    }
    readonly property var positions: paired ? reader.splitLayout : reader.unifiedLayout
    readonly property var blocks: pagedDiff ? source.media.changes : positions.blocks || []
    readonly property var hunks: pagedDiff ? source.media.hunks : positions.hunks || []
    readonly property real offset: code.contentY-code.originY
    function restore(y) { code.forceLayout(); rail.seek(y) }
    function focusComparison() {
        const y=offset
        expanded=!expanded
        Qt.callLater(()=>restore(y))
    }
    signal stepFile(int by)
    function selectRow(index,reveal) {
        if (index<0 || index>=rows.length) return
        hunk=first(rows[index]).hunk
        block=0
        for (let i=1;i<blocks.length && blocks[i]<=index;++i) block=i
        markedRow=index
        if (reveal) {
            rail.stop()
            code.forceLayout()
            code.positionViewAtIndex(Math.max(0,index-1),ListView.Beginning)
            code.forceActiveFocus()
        }
    }
    function move(index) {
        if (!blocks.length) return
        const next=Math.max(0,Math.min(blocks.length-1,index))
        if (paged) pageView.seek(blocks[next])
        else selectRow(blocks[next],true)
    }
    function jump(by) {
        if (!hunks.length) return
        const next=(hunk+by+hunks.length)%hunks.length
        if (paged) pageView.seek(hunks[next])
        else selectRow(hunks[next],true)
    }
    // A selection may be many screens away. Anchor a display change to
    // the first visible row and the displacement into its wrapped text.
    function anchor(layout=false) {
        const i=code.indexAt(code.contentX+1,code.contentY+0.1)
        const row=rows[i]
        if (!row) return {path:title,offset,layout}
        const l=part(row,true)?.left, r=part(row,false)?.right
        const item=code.itemAtIndex(i)
        return {path:title,offset,layout,old:!r,line:Number(r || l),skip:item ? code.contentY-item.y : 0,
                top:first(row),mark:markedRow>=0 && rows[markedRow] ? first(rows[markedRow]) : null}
    }
    function lineIndex(n,old) {
        return n>0 ? rows.findIndex(row=>Number(part(row,old)?.[old?"left":"right"])===n) : -1
    }
    function gotoNumber(n,old) {
        const i=lineIndex(n,old)
        if (i<0) return false
        selectRow(i,true)
        return true
    }
    function resume() {
        const a=pending
        pending=null
        if (!a || a.path!==title) return
        if (a.explicit && paged && pageView) {
            pageView.gotoLine(a.line,a.old)
            return
        }
        if (!rows.length) return
        if (a.explicit) {
            if (!gotoNumber(a.line,a.old)) {
                restore(a.offset)
                locate("Line not found on this side.")
            }
            return
        }
        // Both layouts are indexed by the reader. A wrap or column switch
        // needs no line search and must not take focus from the controls.
        if (a.layout && a.mark) selectRow(visibleIndex(a.mark),false)
        restoreAnchor(a)
    }
    function restoreAnchor(a) {
        // If the top row was itself the fold, leave its replacement at the
        // same pixel. Navigating to the original hunk would hide the reveal.
        if (a.top?.sign==="@" && a.top.ordinal===a.fold) {
            restore(a.offset)
            return
        }
        let i=a.layout && a.top ? visibleIndex(a.top) : lineIndex(a.line,a.old)
        if (i<0 && a.layout && a.top?.contextId<source.lines.length)
            i=visibleIndex(source.lines[a.top.contextId])
        if (!(i>=0 && i<rows.length)) { restore(a.offset); return }
        code.forceLayout()
        code.positionViewAtIndex(i,ListView.Beginning)
        const item=code.itemAtIndex(i)
        if (item && a.skip>0) rail.advanceTo(item.y+Math.min(a.skip,item.height-1))
    }
    function display(settings,where=null) {
        if (paged) { work.setDiffOptions(settings); return }
        const onlyStyle=Object.keys(settings).every(k=>k==="colors" || k==="marks")
        // A style change may require a fresh comparison when syntax inputs
        // were never loaded. Do not carry projected row numbers across it.
        pending=onlyStyle && !reader.expanded ? {appearance:true,path:title} : where || anchor()
        work.setDiffOptions(settings)
    }
    function setWrap(value) {
        if (paged) { pageView.rewrap(value); return }
        pending=anchor(true)
        wrap=value
        code.contentX=0
        Qt.callLater(resume)
    }
    function setSplit(value) {
        pending=anchor(true)
        sideBySide=value
        Qt.callLater(resume)
    }
    function pick(ordinal,left,modifiers) {
        code.forceActiveFocus()
        const edit=canApply
        if ((modifiers & Qt.ShiftModifier) && startLine!==null && (edit || !paired || left===startLeft)) {
            const lines=edit ? source.lines : reader.lines
            const a=edit ? startLine : reader.position(startLine,0,false)
            const b=edit ? ordinal : reader.position(ordinal,0,false)
            if (a<0 || b<0) return
            chosen=lines.slice(Math.min(a,b),Math.max(a,b)+1).filter(l=>edit ? l.sign==="+" || l.sign==="-" :
                l.sign!=="@" && (!paired || !!(left ? l.left : l.right))).map(l=>l.ordinal)
        } else {
            startLine=ordinal
            startLeft=left
            if (edit || (modifiers & Qt.ControlModifier))
                chosen=selected.has(ordinal) ? chosen.filter(n=>n!==ordinal) : chosen.concat(ordinal)
            else chosen=[ordinal]
        }
    }
    function copyDiff() {
        Window.window.browser.copyText(reader.lines.map(l=>l.sign==="@" ? l.line : l.sign+l.line).join("\n"))
    }
    function rangeText() {
        const chunks=[]
        const r=range
        for (let i=r.first;i<=r.last;++i) {
            const line=part(rows[i],r.left)
            if (!line) continue
            const text=line.line || ""
            const from=segment(line)?.start ?? line.start ?? 0
            const rawIndex=pos=>{
                if (!line.rich || text.indexOf("\t")<0) return from+pos
                let col=0, j=from
                while (j<text.length && col<pos) col+=text[j++]==="\t" ? 4 : 1
                return j
            }
            chunks.push(text.slice(i===r.first ? rawIndex(r.begin) : 0,i===r.last ? rawIndex(r.end) : text.length))
        }
        return chunks.join("\n")
    }
    function copySelection() {
        if (range) { Window.window.browser.copyText(rangeText()); return }
        Window.window.browser.copyText(reader.lines.filter(l=>selected.has(l.ordinal)).map(l=>l.line).join("\n"))
    }
    function locate(error="") {
        prompt.discard=false
        prompt.problem=error
        if (!error) { prompt.old=paged && !pagedDiff && !pageView.side && source.media.mode!=="After"; number.clear() }
        prompt.open()
        number.forceActiveFocus()
        number.selectAll()
    }
    function confirmDiscard(index) {
        prompt.discard=true
        prompt.problem=""
        prompt.target={file:work.file,hunk:index,lines:chosen.slice()}
        prompt.open()
    }
    component DiffKey: Hotkey {
        host: view.Window.window; scope: "Diff"
        available: view.keys; autoRepeat: true
    }
    DiffKey { sequence: "F7"; label: "Next hunk"; onActivated: view.jump(1) }
    DiffKey { sequence: "Shift+F7"; label: "Previous hunk"; onActivated: view.jump(-1) }
    component CopyKey: DiffKey {
        available: view.keys && code.activeFocus && (!!view.range || view.chosen.length>0)
        label: "Copy selected lines"
        onActivated: view.copySelection()
    }
    CopyKey { sequence: "Ctrl+C" }
    CopyKey { sequence: "Ctrl+Insert" }
    titleBar: DiffBar {
        pane: view
        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 6
    }
    Controls.Popup {
        id: prompt
        property bool old: false
        property bool discard: false
        property var target: ({})
        property string problem: ""
        parent: view; modal: true; dim: false; focus: true; padding: 15; margins: 7
        x: view.width-width-5; y: 40
        width: Math.min(370,view.width-8)
        height: promptBody.implicitHeight+2*padding
        onOpened: view.Window.window.diffPrompt=true
        onClosed: view.Window.window.diffPrompt=false
        background: PopupFrame {}
        function accept() {
            if (discard) {
                close()
                if (view.canApply && !view.staged && target.file===view.work.file)
                    view.work.run("discard",target)
                return
            }
            const n=Number(number.text)
            if (!Number.isSafeInteger(n) || n<1) { problem="Enter a line number."; return }
            if (view.paged) { close(); view.pageView.gotoLine(n,old) }
            else if (view.gotoNumber(n,old)) close()
            else if (view.options.fullText) problem="Line not found on this side."
            else {
                close()
                view.display({fullText:true},{old,line:n,path:view.title,offset:view.offset,explicit:true})
            }
        }
        contentItem: ColumnLayout {
            id: promptBody
            spacing: 9
            Label {
                Layout.fillWidth: true; font.bold: true; color: "#ffbd61"
                text: prompt.discard ? "Discard "+(prompt.target.lines?.length ? prompt.target.lines.length+" selected lines" :
                    "hunk "+(prompt.target.hunk+1))+"?" : "Go to line"
            }
            Label {
                Layout.fillWidth: true; visible: prompt.discard; elide: Text.ElideMiddle
                text: view.title
            }
            RowLayout {
                visible: !prompt.discard
                Key { visible: !view.paged || view.pagedDiff || view.source.media.inputs.length===2; text: "Before"; lit: prompt.old; onClicked: {prompt.old=true; number.forceActiveFocus()} }
                Key { visible: !view.paged || view.pagedDiff || view.source.media.inputs.length===2; text: "After"; lit: !prompt.old; onClicked: {prompt.old=false; number.forceActiveFocus()} }
                Field {
                    id: number
                    objectName: "diffLine"; search: false; placeholderText: "Line"
                    Layout.fillWidth: true; Layout.minimumWidth: 45
                    validator: RegularExpressionValidator { regularExpression: /[0-9]{1,16}/ }
                    onAccepted: prompt.accept()
                }
            }
            Label { visible: !!text; text: prompt.problem; color: "#ffb393" }
            RowLayout {
                Item { Layout.fillWidth: true }
                Key { text: "Cancel"; onClicked: prompt.close() }
                Key {
                    objectName: "diffConfirm"
                    kind: prompt.discard ? Key.Danger : Key.Primary; text: prompt.discard ? "Discard" : "Go"
                    onClicked: prompt.accept()
                }
            }
        }
    }
    inset: "#111719"
    Rectangle {
        id: banner
        visible: !media.active && (!view.compactReview || view.paired)
        width: parent.width; height: visible ? 33 : 0; color: "#20262b"
        Label {
            x: 10; width: parent.width*(view.paired ? view.ratio : 0.5)-18; height: parent.height
            text: "−   "+view.leftName; font.pixelSize: 12; font.bold: true; color: "#f7a899"
        }
        Label {
            x: parent.width*(view.paired ? view.ratio : 0.5)+10; width: parent.width-x-10; height: parent.height
            text: "+   "+view.rightName; font.pixelSize: 12; font.bold: true; color: "#87d9bc"
        }
    }
    component NumberLabel: Label {
            width: 45; height: 23; horizontalAlignment: Text.AlignRight
            mono: true; font.pixelSize: 12; color: "#90a0ab"
        }
    component Cell: Rectangle {
        id: cell
        required property var dataRow
        required property bool leftSide
        required property int rowIndex
        objectName: "diffCell-"+(dataRow?.ordinal ?? -1)
        T.ContextMenu.onRequested: p=>{
            const line=cell.dataRow
            if (!line) return
            const win=cell.Window.window
            const verb=view.staged ? "unstage" : "stage"
            const label=view.staged ? "Unstage" : "Stage"
            const canStage=view.canApply && line.contextId===undefined
            win.showMenu(cell,p,view.title,[
                view.range && Actions.item("Copy selection",()=>view.copySelection(),"Ctrl+C"),
                (view.historical || (view.localPatch && !view.filtered)) && Actions.item("Save file patch…",()=>view.savePatch()),
                view.historical && Actions.item("Copy file as patch",()=>view.source.copyPatch()),
                canStage && Actions.item(view.chosen.length ? "Save selected lines as patch…" : "Save hunk as patch…",
                    ()=>view.savePatch(line.hunk,view.chosen)),
                Actions.item("Copy line",()=>win.browser.copyText(line.line || "")),
                view.chosen.length && Actions.item("Copy selected lines",()=>view.copySelection(),"Ctrl+C"),
                Actions.item("Copy displayed text",()=>view.copyDiff()),
                canStage && Actions.item(view.chosen.length ? "Copy selected lines as patch" : "Copy hunk as patch",
                    ()=>view.work.copyPatch(line.hunk,view.chosen)),
                view.localPatch && !view.filtered && Actions.item("Copy file as patch",()=>view.work.copyPatch()),
                Actions.item("Copy path",()=>win.browser.copyText(view.title)),
                canStage && cell.delta && Actions.item(label+" line",()=>view.work.run(verb,{lines:[line.ordinal]}),"",true),
                canStage && line.hunk>=0 && Actions.item(label+" hunk",()=>view.work.run(verb,{hunk:line.hunk})),
                canStage && !view.staged && Actions.item(view.chosen.length ? "Discard selected lines…" : "Discard hunk…",
                    ()=>view.confirmDiscard(line.hunk),"",false,true),
                view.hunks.length>1 && Actions.item("Previous hunk",()=>view.jump(-1),"Shift+F7",true),
                view.hunks.length>1 && Actions.item("Next hunk",()=>view.jump(1),"F7"),
                Actions.item(view.expanded ? "Restore panels" : "Focus comparison",()=>view.focusComparison(),"",true),
                view.width>=640 && Actions.item(view.paired ? "Unified diff" : "Split diff",()=>view.setSplit(!view.paired))
            ])
        }
        readonly property string mark: dataRow?.sign || ""
        readonly property bool delta: mark==="+" || mark==="-"
        readonly property bool chosen: view.selected.has(dataRow?.ordinal)
        function characterAt(p) {
            const pos=body.mapFromItem(code.contentItem,p.x,p.y)
            return body.positionAt(pos.x,pos.y)
        }
        readonly property int gutter: (view.paired ? 77 : 122)+code.extraWidth
        readonly property var section: view.segment(dataRow)
        // Empty sides can retain a previously wrapped TextEdit height
        // after changing layout. Only the side with text sets the row size.
        implicitHeight: dataRow ? Math.max(code.minimumRowHeight,body.implicitHeight+6+disclosure.height) : code.minimumRowHeight
        color: chosen ? "#69502b" : mark==="+" ? (view.Window.window?.skin?.["Diff.AddedBG"] || "#18382e") :
               mark==="-" ? (view.Window.window?.skin?.["Diff.DeletedBG"] || "#402629") :
               mark==="@" ? "#203342" : dataRow ? "#111719" : "#151d1e"
        NumberLabel { x: code.extraWidth; text: (view.paired && !cell.leftSide ? cell.dataRow?.right : cell.dataRow?.left) || "" }
        NumberLabel { visible: !view.paired; x: 46+code.extraWidth; text: cell.dataRow?.right || "" }
        Label {
            x: cell.gutter-22; height: 23; mono: true; font.bold: true
            text: cell.chosen && view.canApply ? "✓" : cell.mark==="@" ? "" : cell.mark
            color: cell.chosen ? "#ffcb69" : cell.mark==="+" ? "#82e4b7" : "#ff9f90"
        }
        Item {
            x: cell.gutter; y: 3+disclosure.height
            width: Math.max(5,parent.width-x-9-(view.paired && cell.leftSide ? 0 : rail.trackWidth))
            height: body.implicitHeight
            clip: !view.wrap
            TextEdit {
                id: body
                objectName: "diffText-"+(cell.dataRow?.ordinal ?? -1)
                readOnly: true; activeFocusOnPress: false; selectByMouse: false; persistentSelection: true
                selectionColor: "#986321"; selectedTextColor: "white"
                readonly property var span: view.range
                onSpanChanged: {
                    const r=span
                    if (!r || r.left!==cell.leftSide || cell.rowIndex<r.first || cell.rowIndex>r.last) deselect()
                    else select(cell.rowIndex===r.first ? r.begin : 0,cell.rowIndex===r.last ? r.end : length)
                }
                x: view.wrap ? 0 : -code.contentX
                width: parent.width
                text: cell.section?.rich || cell.dataRow?.rich || cell.dataRow?.line || ""
                textFormat: cell.dataRow?.rich ? Text.RichText : Text.PlainText
                tabStopDistance: metrics.advanceWidth*(view.work.prefs.tabWidth || 4)
                font.pixelSize: view.work.prefs.fontSize || 13; font.family: metrics.font.family
                wrapMode: view.wrap ? TextEdit.WrapAnywhere : TextEdit.NoWrap
                color: cell.mark==="@" ? "#92c2ea" : cell.mark==="+" ? "#c9efda" : cell.mark==="-" ? "#ffcdc6" : "#d2d8de"
            }
        }
        MouseArea {
            anchors.fill: parent
            enabled: !!cell.dataRow
            preventStealing: true
            cursorShape: mouseX>=cell.gutter ? Qt.IBeamCursor : view.canApply && cell.delta ? Qt.PointingHandCursor : Qt.ArrowCursor
            property int start: -1
            property real pressX
            property real pressY
            onPressed: event=>{
                rail.stop()
                view.range=null
                start=event.x<cell.gutter ? -1 : cell.characterAt(mapToItem(code.contentItem,event.x,event.y))
                pressX=event.x; pressY=event.y
            }
            onPositionChanged: event=>{
                if (!pressed || start<0 || (!view.range && Math.abs(event.x-pressX)+Math.abs(event.y-pressY)<4)) return
                const p=mapToItem(code.contentItem,event.x,event.y)
                const index=code.indexAt(Math.max(0,Math.min(code.contentWidth-1,p.x)),p.y)
                const endCell=code.itemAtIndex(index)?.cellAt(cell.leftSide)
                if (!endCell?.dataRow) return
                const dest=endCell.characterAt(p)
                const reverse=index<cell.rowIndex || (index===cell.rowIndex && dest<start)
                if (!view.range) {view.chosen=[]; view.startLine=null; code.forceActiveFocus()}
                view.range={left:cell.leftSide,first:Math.min(index,cell.rowIndex),last:Math.max(index,cell.rowIndex),
                            begin:reverse ? dest : start,end:reverse ? start : dest}
            }
            onClicked: event=>{
                if (view.range) return
                if (cell.dataRow.contextId===undefined) view.selectRow(cell.rowIndex,false)
                if (!view.loading && !view.work.writing && (view.canApply ? cell.delta : cell.mark!=="@"))
                    view.pick(cell.dataRow.ordinal,cell.leftSide,event.modifiers)
            }
        }
        Loader {
            id: disclosure
            active: !!cell.dataRow?.parts
            x: cell.gutter; width: Math.max(0,parent.width-x-rail.trackWidth)
            height: active ? 23 : 0
            sourceComponent: LineDisclosure {
                line: cell.dataRow
                part: view.openLines[line?.ordinal] ?? -1
                onRequested: next=>view.showPart(line,next)
            }
        }
    }
    ListView {
        id: code
        objectName: "patch"
        enabled: view.source.pendingFile<0
        anchors { top: banner.bottom; bottom: foot.top; left: parent.left; right: parent.right }
        clip: true; boundsBehavior: Flickable.StopAtBounds
        // Recoloring the same lines must not destroy their delegates.
        readonly property var displayed: view.rows
        model: displayed.length+(view.tail ? 1 : 0)
        readonly property int extraWidth: view.positions.numberInset || 0
        readonly property int minimumRowHeight: 23
        readonly property real page: height-(sideScroll.visible ? sideScroll.height : 0)
        // If all logical rows fit on one page, wrapping alone can produce
        // overflow. Keep that one page of delegates measured for pixel seeks.
        readonly property bool singlePage: count<=Math.ceil(height/minimumRowHeight)
        displayMarginBeginning: singlePage ? contentHeight : 0
        displayMarginEnd: displayMarginBeginning
        TextMetrics { id: metrics; text: " "; font.family: view.work.prefs.codeFont || Materials.codeFont; font.pixelSize: view.work.prefs.fontSize || 13 }
        TextMetrics { id: columnMetric; text: "M"; font: metrics.font }
        readonly property real firstWidth: view.paired ? Math.round(width*view.ratio) : width
        readonly property real narrowest: view.paired ? Math.min(firstWidth,width-firstWidth) : width
        contentWidth: width+(view.wrap ? 0 : Math.max(0, (view.paired ? 108 : 153)+code.extraWidth+
                      columnMetric.advanceWidth*Math.max(view.positions.columns || 0,view.expandedColumns)-narrowest))
        flickableDirection: Flickable.AutoFlickIfNeeded
        T.ScrollBar.horizontal: T.ScrollBar {
            id: sideScroll
            objectName: "horizontalRail"
            visible: code.contentWidth>code.width
            implicitHeight: background.implicitHeight
            padding: 2
            rightPadding: 2+(rail.travel>0 ? rail.trackWidth : 0)
            minimumSize: Math.min(1,26/Math.max(1,availableWidth))
            hoverEnabled: true
            contentItem: ScrollGrip { horizontal: true; pressed: sideScroll.pressed; hovered: sideScroll.hovered }
            background: ScrollWell { horizontal: true }
        }
        footer: Item { height: sideScroll.visible ? sideScroll.height : 0 }
        onDisplayedChanged: {
            rail?.stop()
            if (view.folding) return
            // A pending discard refers to this exact review, even if the
            // refreshed file occupies the same slot.
            if (prompt.visible && prompt.discard) prompt.close()
            if (view.pending?.appearance && view.rows.length && view.pending.path===view.title) {
                view.pending=null
                return
            }
            if (!view.pending?.layout) view.openLines=({})
            view.range=null
            if (!view.pending?.layout) { view.chosen=[]; view.startLine=null }
            view.hunk=0; view.block=0; view.markedRow=-1
            contentX=0
            if (view.pending && (view.rows.length || view.pending.explicit)) Qt.callLater(view.resume)
            else { view.pending=null; positionViewAtBeginning() }
        }
        delegate: Item {
            id: row
            function cellAt(left) { return left ? before : after }
            readonly property var entry: code.displayed[index]
            readonly property var line: view.first(entry)
            readonly property var gap: !entry ? view.tail : line?.sign==="@" ? view.gaps[line.ordinal] : null
            required property int index
            // Slide the text in each column, preserving both gutters and the divider.
            x: code.contentX
            width: code.width
            height: gap ? 26 : Math.max(before.implicitHeight,view.paired ? after.implicitHeight : 0)
            Cell {
                id: before; rowIndex: row.index
                height: row.height
                width: code.firstWidth
                dataRow: view.paired ? row.entry?.before : row.entry
                leftSide: true
            }
            Cell {
                id: after; rowIndex: row.index
                visible: view.paired; x: before.width; height: row.height
                width: row.width-x; dataRow: row.entry?.after; leftSide: false
            }
            Loader {
                active: !!row.gap || row.line?.contextId!==undefined
                anchors.fill: parent
                sourceComponent: FoldMark { pane: view; gap: row.gap; line: row.line }
            }
            Rectangle {
                visible: row.index===view.markedRow
                width: row.width; height: row.height; color: "transparent"; border.color: "#bc8d4e"
            }
        }
    }
    // The change lanes use logical rows. At fraction p of the scroll run,
    // put row p*count (including its wrapped fraction) at p of the viewport.
    // This reaches both endpoints exactly, without using estimated heights.
    QtObject {
        id: rowMap
        readonly property real size: code.page/Math.max(1,code.minimumRowHeight*code.count)
        property real position: 0
        function seek(p) {
            // A release can arrive before the next delegate layout.
            position=p
            if (p<=0) { code.positionViewAtBeginning(); return }
            if (p>=1) { code.positionViewAtEnd(); return }
            const line=p*code.count
            const i=Math.floor(line)
            if (!code.itemAtIndex(i)) code.positionViewAtIndex(i,ListView.Center)
            const row=code.itemAtIndex(i)
            if (row) code.contentY=row.y+(line-i)*row.height-p*code.page
        }
        function update() {
            if (code.singlePage || code.page<=0) return
            if (code.atYBeginning) { position=0; return }
            if (code.atYEnd) { position=1; return }
            // Each row is taller than its share of the page, so the
            // intersection is unique. Search only the visible delegates.
            const step=code.page/code.count
            let low=code.indexAt(code.contentX+1,code.contentY+0.1)
            if (low<0) return
            let high=Math.min(code.count-1,low+Math.ceil(code.page/code.minimumRowHeight))
            while (low<=high) {
                const i=(low+high)>>1
                const row=code.itemAtIndex(i)
                if (!row) { high=i-1; continue }
                const delta=code.contentY+step*i-row.y
                if (delta<0) high=i-1
                else if (delta>row.height-step) low=i+1
                else {
                    position=(i+delta/(row.height-step))/code.count
                    return
                }
            }
        }
    }
    Connections {
        target: code
        function onContentYChanged() { Qt.callLater(rowMap.update) }
        function onContentHeightChanged() { Qt.callLater(rowMap.update) }
        function onPageChanged() { Qt.callLater(rowMap.update) }
        function onCountChanged() { Qt.callLater(rowMap.update) }
    }
    Rail {
        id: rail
        view: code
        estimatedExtent: true
        mapping: code.singlePage ? null : rowMap
        objectName: "diffRail"
        overview: Canvas {
            objectName: "diffMap"
            readonly property var layout: view.positions
            onLayoutChanged: requestPaint()
            onHeightChanged: requestPaint()
            onWidthChanged: requestPaint()
            onPaint: {
                const c=getContext("2d")
                c.reset()
                const stride=height/Math.max(1,code.count)
                const w=view.paired ? width/2 : width
                for (const left of [true,false]) {
                    const runs=(left ? layout.removed : layout.added) || []
                    c.fillStyle=left ? "#de897c" : "#6ebda5"
                    for (let i=0;i<runs.length;i+=2)
                        c.fillRect(left ? 0 : width-w,Math.floor(runs[i]*stride),w,Math.max(2,(runs[i+1]-runs[i])*stride))
                }
            }
        }
    }
    Divider {
        visible: view.paired && code.count>0
        x: Math.round(code.width*view.ratio)-width/2; y: code.y; height: code.height
        onShift: delta => view.ratio = Math.max(0.25,Math.min(0.75,view.ratio+delta/code.width))
        onReset: view.ratio = 0.5
    }
    Loader {
        id: media
        anchors.fill: code
        active: view.mediaPreview
        visible: active
        sourceComponent: view.paged ? pages : images
        Component { id: pages; PageReview { pane: view } }
        Component { id: images; MediaReview { pane: view } }
    }
    Column {
        anchors.centerIn: code; width: Math.max(0,code.width-36); spacing: 12
        visible: !code.count && !media.active
        Label {
            width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
            text: view.source.summary || view.readError || (view.source.busy ? "Reading…" : view.title ? "No text changes" : "Choose a file")
        }
        Key {
            objectName: "openOriginal"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: view.editOriginal && code.height>=94
            blocked: view.loading || view.work.writing
            text: "Open in editor"; hintDetail: view.title
            onClicked: view.work.launch("editor",view.entry.name)
        }
    }
    component PositionDisplay: Readout {
        id: display
        required property string title
        required property int position
        required property int total
        property string message: ""
        readonly property string values: (position+1)+"/"+total
        readonly property string fullText: message || (total ? title+" "+values : "")
        // Only a pane resize changes the socket. Reserve the same digits
        // throughout a comparison, including a jump across a power of ten.
        readonly property int digits: String(total).length
        Layout.preferredWidth: view.width>=780 ? 150 : view.width>=630 ? 116 : 94
        Layout.fillWidth: true; Layout.maximumWidth: Layout.preferredWidth
        Layout.minimumWidth: 65
        Layout.preferredHeight: 29
        illuminated: !!fullText
        Accessible.role: Accessible.StaticText
        Accessible.name: fullText
        Label {
            objectName: display.objectName+"Text"
            anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
            horizontalAlignment: Text.AlignHCenter
            readonly property bool shortForm: (display.title.length+2+display.digits*2)*7.3>width
            readonly property bool stacked: shortForm && (display.digits*2+3)*5.7>width
            text: display.message || (!display.total ? "" : stacked ?
                  display.title[0]+" "+(display.position+1)+"\n/"+display.total :
                  (shortForm ? display.title[0] : display.title)+" "+display.values)
            color: display.ink; mono: true
            font.pixelSize: stacked ? 10 : 12; font.weight: Font.DemiBold
            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9
        }
        HoverHandler { id: hover }
        Tip { shown: hover.hovered && display.illuminated; text: display.fullText }
    }
    Rectangle {
        id: foot
        anchors.bottom: parent.bottom; width: parent.width; height: 45; color: "#34373e"
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6; spacing: 4
            Key { visible: !view.compactReview; symbol: "prev"; hint: "Previous file"; onClicked: view.stepFile(-1) }
            Key { visible: !view.compactReview; symbol: "next"; hint: "Next file"; onClicked: view.stepFile(1) }
            Key {
                id: fileKey
                objectName: "operation-"+(view.fileAction || "copyPath")
                Layout.leftMargin: 9
                visible: view.localControls
                Layout.preferredWidth: view.width>=720 ? 164 : view.width>=630 ? 122 : view.width>=525 ? 88 : 68
                available: !!view.fileAction || !!view.entry.name
                blocked: view.loading || view.work.writing
                kind: view.fileAction==="discard" ? Key.Danger : Key.Utility
                legendLight: kind===Key.Danger ? Readout.Red : Readout.White
                text: !available ? "" : !view.fileAction ? (view.width<630 ? "Copy" : "Copy path") :
                      view.fileAction==="ignore" ? (view.width<630 ? "Ignore…" : "Ignore file…") :
                      view.width<720 ? "Discard…" : "Discard file edits…"
                hint: !available ? "" : !view.fileAction ? "Copy repository-relative path" :
                      view.fileAction==="discard" ? "Discard all unstaged edits to this file" : "Add file to .gitignore"
                hintDetail: view.title
                KeySeparator { x: -7 }
                onClicked: if (view.fileAction) view.fileRequested()
                           else view.Window.window.browser.copyText(view.entry.name)
            }
            PositionDisplay {
                objectName: "changePosition"
                visible: !view.compactReview || view.width>=400 || view.filtered
                Layout.leftMargin: view.width>=630 ? 5 : 0
                readonly property bool byFile: !view.hunks.length && !!view.entry.path
                title: byFile ? "File" : "Change"
                position: byFile ? view.filePosition : view.block
                total: byFile ? view.fileTotal : view.blocks.length
                backlight: view.filtered ? Readout.Amber : Readout.Mint
                message: view.filtered ? "Filter "+[view.options.ignoreSpaces ? "spaces" : "",
                    view.options.ignoreCR ? "CR" : ""].filter(Boolean).join(" + ") : ""
            }
            Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
            Key {
                symbol: "prev"; available: view.hunks.length>1; blocked: view.loading
                hint: "Previous hunk   "+Commands.display("Shift+F7"); onClicked: view.jump(-1)
            }
            PositionDisplay {
                objectName: "hunkPosition"
                title: "Hunk"; position: view.hunk; total: view.hunks.length
                message: !total ? view.fileKind : ""
            }
            Key {
                symbol: "next"; available: view.hunks.length>1; blocked: view.loading
                hint: "Next hunk   F7"; onClicked: view.jump(1)
            }
            Key {
                id: applyKey
                objectName: view.filtered ? "clearDiffFilters" : view.wholeFile ? "applyFile" : "applyHunk"
                Layout.preferredWidth: view.width>=630 ? 146 : view.width>=525 ? 108 : 84
                visible: view.localControls || view.filtered
                available: view.filtered || view.wholeFile || (view.stageable && !view.mediaPreview && view.hunks.length>0)
                legendLight: view.filtered ? Readout.Amber : Readout.Mint
                kind: Key.Primary
                blocked: view.loading || view.work.writing
                text: !available ? "" : view.filtered ? (view.width<525 ? "Clear" : "Clear filters") :
                      (view.staged ? "Unstage " : "Stage ")+(view.wholeFile ? "file" :
                      view.chosen.length ? view.chosen.length+(view.chosen.length===1 ? " line" : " lines") : "hunk")
                hint: view.filtered ? "Clear filters" : text
                hintDetail: view.wholeFile ? view.title : ""
                onClicked: if (view.filtered) view.display({ignoreSpaces:false,ignoreCR:false})
                           else if (view.wholeFile) view.work.run(view.staged ? "unstage" : "stage",{file:view.source.file})
                           else view.work.run(view.staged ? "unstage" : "stage",{hunk:view.hunk,lines:view.chosen})
            }
        }
    }
}

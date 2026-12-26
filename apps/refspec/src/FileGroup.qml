pragma ComponentBehavior: Bound
import QtQuick
import "Actions.js" as Actions
import "Commands.js" as Commands

Rectangle {
    id: list
    required property var work
    required property string group
    readonly property bool staged: group==="staged"
    readonly property bool saved: group==="saved"
    readonly property bool conflict: group==="conflicts"
    readonly property string caption: saved ? "Saved paths" : conflict ? "Unresolved" : staged ? "Staged" : "Unstaged"
    readonly property int count: items.count
    readonly property int fileIndex: Actions.fileIndex(work)
    readonly property bool reviewHeld: marked.length>1 || fileRail.scrolling
    readonly property bool locked: work.writing || work.scanning
    readonly property bool selectable: !saved && !conflict
    readonly property string operation: staged ? "unstage" : "stage"
    property int anchorRow: -1
    property var marked: []
    function apply() {
        if (locked || !marked.length || !selectable) return
        work.run(operation,{paths:marked.map(i=>items.model[i].index)})
    }
    function clear() { marked=[]; anchorRow=-1 }
    color: "#181d21"
    Label {
        id: heading
        x: 10; height: 34
        text: "■   "+list.caption.toUpperCase()
        font.pixelSize: 11; font.weight: Font.Black; font.letterSpacing: 0.7
        color: list.conflict ? "#ffac9b" : list.staged ? "#96dcc0" : "#ced6dd"
    }
    Meter {
        anchors.left: heading.right; anchors.leftMargin: 8
        anchors.verticalCenter: heading.verticalCenter
        text: String(items.count)
    }
    Key {
        anchors.right: parent.right; anchors.rightMargin: 6; height: 28; y: 3
        width: 106; legendLight: Readout.White
        visible: !list.saved && !list.conflict && items.count>0
        blocked: list.locked
        objectName: list.operation+"Group"
        text: (list.staged ? "Unstage " : "Stage ")+(list.marked.length>1 ? list.marked.length : "all")
        onClicked: if (list.marked.length>1) list.apply(); else list.work.run(list.operation+"All")
    }
    ListView {
        id: items
        objectName: list.group
        anchors.fill: parent; anchors.topMargin: 34
        clip: true; boundsBehavior: Flickable.StopAtBounds
        model: list.work.files.filter(f=>list.saved || (list.conflict ? f.conflict : !f.conflict && !!f.staged===list.staged))
        currentIndex: model.findIndex(f=>f.index===list.fileIndex)
        keyNavigationEnabled: false
        onModelChanged: list.clear()
        onCurrentIndexChanged: if (currentIndex<0) list.clear()
        function choose(index,modifiers=Qt.NoModifier) {
            if (list.locked || index<0 || index>=count) return
            forceActiveFocus()
            if (list.selectable) {
                if (modifiers & Qt.ShiftModifier) {
                    if (list.anchorRow<0) list.anchorRow=Math.max(0,currentIndex)
                    const start=Math.min(index,list.anchorRow)
                    list.marked=Array.from({length:Math.abs(index-list.anchorRow)+1},(_,i)=>i+start)
                } else if (modifiers & Qt.ControlModifier) {
                    const prior=list.marked.length ? list.marked : currentIndex<0 ? [] : [currentIndex]
                    list.marked=prior.includes(index) ? prior.filter(i=>i!==index) : prior.concat(index).sort((a,b)=>a-b)
                    list.anchorRow=index
                    if (list.marked.length && !list.marked.includes(index)) index=list.marked[list.marked.length-1]
                } else {
                    list.marked=[index]
                    list.anchorRow=index
                }
            }
            list.work.choose(model[index].index)
        }
        function localKeys() { return Actions.fileKeys().concat(list.selectable ?
            [["Files","Select a range",Commands.extendRange],["Files","Select this group",Commands.display("Ctrl+A")],
             ["Files",list.staged ? "Unstage selection" : "Stage selection","Space"]] : []) }
        Keys.onUpPressed: event=>choose(currentIndex-1,event.modifiers)
        Keys.onDownPressed: event=>choose(currentIndex+1,event.modifiers)
        function transfer(event) {
            if (!list.selectable || currentIndex<0 || list.locked) {event.accepted=false;return}
            if (list.marked.length>1) list.apply()
            else list.work.run(list.operation,{file:model[currentIndex].index})
        }
        Keys.onPressed: event=>{
            if (!list.locked && list.selectable && event.matches(StandardKey.SelectAll) && count) {
                if (currentIndex<0) choose(0)
                list.marked=model.map((_,i)=>i)
                event.accepted=true
            } else if (event.key===Qt.Key_Escape && list.marked.length>1) {
                list.clear()
                event.accepted=true
            }
        }
        Keys.onReturnPressed: choose(Math.max(0,currentIndex))
        delegate: PathRow {
            id: path
            Keys.onSpacePressed: event=>items.transfer(event)
            width: fileRail.rowWidth
            multi: list.marked.length>1 && list.marked.includes(index) ? list.marked.length : 0
            onApplyMarked: list.apply()
            selection: multi ? list.marked.map(i=>items.model[i]) : [modelData]
            MouseArea {
                anchors.fill: parent; anchors.rightMargin: 34
                enabled: list.selectable
                onClicked: event=>items.choose(path.index,event.modifiers)
            }
            work: list.work
            chosen: multi>0 || list.fileIndex===modelData.index
            fileAction: list.saved || list.conflict ? "" : list.staged ? "unstage" : "stage"
            onClicked: items.choose(index)
        }
    }
    Rail { id: fileRail; view: items }
}

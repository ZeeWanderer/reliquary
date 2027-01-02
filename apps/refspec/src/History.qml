pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import "Commands.js" as Commands
import QtQuick.Templates as T
import "Actions.js" as Actions
import "HistoryActions.js" as HistoryActions
import QtQuick.Layouts

Panel {
    id: history
    objectName: "historyPanel"
    readonly property bool reviewHeld: rail.scrolling || (first>=0 && last>first)
    readonly property int columnInset: rail.trackWidth+4
    required property var browser
    property var hidden: []
    function toggle(field) {
        hidden=hidden.includes(field) ? hidden.filter(name=>name!==field) : hidden.concat(field)
    }
    readonly property bool marks: !!browser.workspace.prefs.authorMarks
    readonly property int authors: width>645 && !hidden.includes("author") ? (marks ? 135 : 112) : 0
    readonly property int hashes: width>925 && !hidden.includes("commit") ? 86 : 0
    readonly property int dates: width>430 && !hidden.includes("date") ? (browser.workspace.prefs.timeStyle==="Date and time" ? 153 : browser.workspace.prefs.timeStyle==="Regional" ? 114 : 91) : 0
    readonly property var timeline: browser.history
    readonly property int tracks: timeline?.tracks ?? 1
    readonly property bool searched: browser.scope!==browser.reference
    readonly property int laneSpacing: Math.min(16,Math.max(9,Math.floor((width*0.26-18)/tracks)))
    readonly property int graph: Math.max(60,(tracks-1)*laneSpacing+39)
    property Item traceOwner
    readonly property int tracedPath: traceOwner?.entry?.pathId ?? -1
    readonly property var decorations: {
        const result={}
        const refs=browser.refs
        for (let i=0;i<refs.length;++i) {
            const item=refs[i]
            if (!result[item.id]) result[item.id]=[]
            if (item.id===browser.head && item.kind==="heads" && item.name===browser.headBranch) continue
            result[item.id].push({kind:item.kind,name:item.name,index:i})
        }
        if (browser.head) {
            if (!result[browser.head]) result[browser.head]=[]
            const name=browser.headBranch || "HEAD"
            result[browser.head].unshift({name,kind:"current"})
        }
        return result
    }
    // Compact a matching upstream only at the same commit. A diverged
    // remote always keeps its full path on a separate row.
    readonly property var badges: {
        const result={}
        const remotes=browser.remotes.slice().sort((a,b)=>b.length-a.length)
        for (const id in decorations) {
            const labels=[]
            const local=new Map()
            for (const item of decorations[id]) {
                if (item.kind==="tags" && (hidden.includes("tags") || browser.workspace.prefs.showTags===false)) continue
                if (item.kind==="remotes" && hidden.includes("remotes")) continue
                if (item.kind==="current" || item.kind==="heads") {
                    const badge=Object.assign({},item)
                    labels.push(badge)
                    local.set(item.name,badge)
                    continue
                }
                if (item.kind==="remotes") {
                    const remote=remotes.find(n=>item.name.startsWith(n+"/"))
                    const branch=remote && local.get(item.name.slice(remote.length+1))
                    if (branch && !branch.upstream && browser.workspace.prefs.compactRefs!==false) {
                        branch.upstream=Object.assign({remote},item)
                        continue
                    }
                }
                labels.push(item)
            }
            result[id]=labels
        }
        return result
    }
    readonly property var tags: {
        const result={}
        for (const key in decorations) result[key]=decorations[key].map(r=>r.name).join("  ·  ")
        return result
    }
    required property var navigation
    function reference(ref) {
        if (ref.kind!=="current") return {id:ref.kind+"/"+ref.name,name:ref.name,ref:ref.index}
        const active=browser.refs.findIndex(r=>r.kind==="heads" && r.name===browser.headBranch)
        return {id:active<0 ? "HEAD" : "heads/"+ref.name,name:ref.name,ref:active,active:true}
    }
    function badgeMenu(owner,p,ref) { navigation.menu(owner,p,reference(ref)) }
    function menu(owner,p,entry,index) {
        if (!entry.id) return
        const win=history.Window.window
        if (includes(index) && last>first) {
            const ids=timeline.orderedIds(first,last)
            if (ids.length!==last-first+1) return
            win.showMenu(owner,p,ids.length+" commits   ·   "+ids[ids.length-1].slice(0,8)+" → "+ids[0].slice(0,8),
                         HistoryActions.range(win,history,ids))
        } else {
            win.showMenu(owner,p,entry.id.slice(0,10)+"   "+entry.subject,HistoryActions.single(win,history,entry,index))
        }
    }
    property int rangeEnd: -1
    readonly property int first: Math.min(browser.selected,rangeEnd)
    readonly property int last: Math.max(browser.selected,rangeEnd)
    function includes(index) { return first>=0 && index>=first && index<=last }
    function pick(index,compare,extend=false) {
        cancelRestore()
        table.pending=-1
        table.forceActiveFocus()
        const id=timeline.row(index).id
        if (!id) return
        if (extend && browser.selected>=0) { rangeEnd=index; return }
        rangeEnd=-1
        if (compare && browser.commit.id && browser.commit.id!==id) browser.reveal(id,browser.commit.id)
        else if (browser.selected!==index || browser.error || browser.comparisonBase) browser.select(index)
    }
    function jumpTo(oid) {
        if (!oid || !timeline) return
        const index=timeline.position(oid)
        if (index>=0 && !searched && (browser.branchFocused || browser.scope==="All branches")) seek(index,true)
        else browser.reveal(oid)
    }
    function seek(index,center=false) {
        if (!timeline || !table.count) return
        cancelRestore()
        rail.stop()
        index=Math.max(0,Math.min(table.count-1,index))
        table.positionViewAtIndex(index,center ? ListView.Center : ListView.Contain)
        table.pending=index
        finishSeek()
    }
    function finishSeek() {
        const index=table.pending
        if (index<0 || !timeline?.row(index).id) return
        table.pending=-1
        pick(index,false)
    }
    Connections {
        target: history.timeline
        function onDataChanged() { Qt.callLater(history.finishSeek) }
        function onExtentChanged() {
            if (table.restoring) Qt.callLater(history.restore)
        }
    }
    readonly property bool reading: table.activeFocus
    property alias draft: match.text
    signal review()
    function focusTable() { table.forceActiveFocus() }
    function find() { match.forceActiveFocus(); match.selectAll() }
    function step(by) {
        seek((table.pending>=0 ? table.pending : table.currentIndex)+by)
    }
    function reportViewport() {
        if (!visible || !timeline || !table.count || table.restoring) return
        const y=Math.max(0,table.contentY-table.originY)
        timeline.visit(y/table.rowHeight,Math.floor((y+table.height)/table.rowHeight))
    }
    function cancelRestore() {
        if (!table.restoring) return
        table.restoring=false
        Qt.callLater(reportViewport)
    }
    function restore() {
        if (!timeline || !visible) return
        if (!table.restoring) { reportViewport(); return }
        rail.stop()
        table.forceLayout()
        // The first page can arrive well before the revision count. Seeking
        // now would overwrite a deeper saved position with that page's end.
        const y=timeline.rowOffset()*table.rowHeight
        if (y>rail.travel && timeline.awaitingCount()) return
        rail.seek(y)
        table.restoring=false
        reportViewport()
    }
    onVisibleChanged: if (visible) Qt.callLater(restore)
    Connections {
        target: history.browser
        function onRevealRow(row) {
            history.cancelRestore()
            rail.stop()
            table.positionViewAtIndex(row,ListView.Center)
            table.forceActiveFocus()
        }
        function onHistoryChanged() {
            history.rangeEnd=-1
            table.pending=-1
            match.clear()
            table.restoring=true
            Qt.callLater(history.restore)
        }
    }
    inset: "#101515"
    titleBar: RowLayout {
        objectName: "historyHeader"
        anchors.fill: parent; anchors.leftMargin: 13; anchors.rightMargin: 7
        Legend { text: "History"; Layout.rightMargin: 4 }
        Key {
            visible: history.first>=0 && history.last>history.first
            Layout.preferredWidth: 132; Layout.preferredHeight: 30
            legendLight: Readout.White
            text: (history.last-history.first+1)+" selected ×"; hint: "Clear commit range"
            onClicked: history.rangeEnd=-1
        }
        Item { Layout.fillWidth: true }

        Readout {
            id: totalsScreen
            visible: history.width>=490 && (!!delta.text || total.available)
            Layout.preferredWidth: total.visible ? (delta.visible ? 202 : 138) : 100
            Layout.minimumWidth: 0
            Layout.preferredHeight: 30
            Layout.rightMargin: 4
            Row {
                id: indicators
                anchors.centerIn: parent; spacing: 12
                readonly property real slot: Math.max(0,totalsScreen.width-18-(total.visible && delta.visible ? spacing : 0))
                Label {
                    id: delta
                    width: indicators.slot*(total.visible ? 0.46 : 1)
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9
                    horizontalAlignment: Text.AlignHCenter
                    visible: !!text; text: history.browser.divergence
                    color: totalsScreen.ink; font.pixelSize: 12; mono: true
                    HoverHandler { id: deltaHover }
                    TapHandler { onTapped: history.jumpTo(history.browser.tracking) }
                    Tip {
                        shown: deltaHover.hovered; text: history.browser.upstream
                        detail: history.browser.tracking ? "↑ Outgoing   ↓ Incoming   ·   Click to locate upstream" : "Upstream missing"
                    }
                }
                Label {
                    id: total
                    width: indicators.slot*(delta.visible ? 0.54 : 1)
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9
                    horizontalAlignment: Text.AlignHCenter
                    readonly property bool available: history.width>716 && (history.timeline?.total ?? -1)>=0
                    visible: available
                    readonly property int count: history.timeline?.total ?? 0
                    text: count.toLocaleString(Qt.locale(),"f",0)+(count===1 ? " commit" : " commits")
                    font.pixelSize: 12; mono: true; color: totalsScreen.ink
                }
            }
        }
        Key {
            objectName: "branchFocus"
            Layout.preferredWidth: 32; Layout.preferredHeight: 30
            symbol: "branch"; lit: history.browser.branchFocused
            enabled: !!history.browser.head
            readonly property string roots: (history.browser.headBranch || "HEAD")+
                (history.browser.tracking ? " and "+history.browser.upstream : "")
            hint: history.browser.headBranch ? "Current branch" : "HEAD only"
            hintDetail: lit ? "Showing "+roots+" · Click for all branches" : "Focus history on "+roots
            onClicked: history.browser.focusBranch(!lit)
        }
        Field {
            id: match
            objectName: "search"
            Layout.preferredHeight: 30
            Layout.preferredWidth: Math.min(280,history.width*0.38); Layout.minimumWidth: 94
            rightPadding: 30
            Accessible.name: "Search history"
            placeholderText: history.searched ? history.browser.scope : "Find message or ID   ↵"
            onAccepted: {
                const term=text.trim()
                if (term) history.browser.search(/^[0-9a-f]{7,64}$/i.test(term) ? "id" : "message",term)
                else if (history.searched) history.browser.clearSearch()
            }
            Keys.onEscapePressed: {
                if (!length && history.searched) history.browser.clearSearch()
                clear()
                table.forceActiveFocus()
            }
            T.AbstractButton {
                objectName: "clearHistorySearch"
                visible: match.length>0 || history.searched
                anchors.right: parent.right; anchors.rightMargin: 2
                anchors.verticalCenter: parent.verticalCenter
                width: 26; height: 25
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                Accessible.name: "Clear history search"
                onClicked: {
                    match.clear()
                    match.forceActiveFocus()
                    if (history.searched) history.browser.clearSearch()
                }
                background: Rectangle {
                    radius: 3
                    color: parent.down ? "#414b50" : parent.hovered ? "#273034" : "transparent"
                    border.color: parent.visualFocus ? "#ffbf65" : "transparent"
                }
                contentItem: Item {
                    Repeater {
                        model: [-45,45]
                        Rectangle {
                            required property int modelData
                            anchors.centerIn: parent
                            width: 13; height: 1.6; radius: 0.8
                            rotation: modelData; antialiasing: true
                            color: "#c1cbd0"
                        }
                    }
                }
                Tip { shown: parent.hovered || parent.visualFocus; text: "Clear history search" }
            }
        }
    }
    component Head: Label {
        font.weight: Font.Black; font.letterSpacing: 1; color: "#b3bdc9"; font.pixelSize: 10; height: parent.height
    }
    RowLayout {
        id: filters
        width: parent.width; height: visible ? 32 : 0
        visible: history.browser.filters.length>0
        ListView {
            Layout.fillWidth: true; Layout.fillHeight: true
            orientation: ListView.Horizontal; clip: true
            model: history.browser.filters
            delegate: Key {
                required property string modelData
                height: 31; lit: true; symbol: "close"
                readonly property bool omit: modelData.startsWith("^")
                readonly property string ref: omit ? modelData.slice(1) : modelData
                text: (omit ? "Exclude  " : "Include  ")+ref.replace(/^(heads|remotes)\//,"")
                hint: "Remove "+ref+" from the history filter"
                onClicked: history.browser.filterRef(ref,0)
            }
        }
        Key { objectName: "resetFilter"; text: "Reset"; onClicked: history.browser.filterRef("",0) }
    }
    Rectangle {
        id: columns
        y: filters.height
        objectName: "historyColumns"
        width: parent.width; height: Materials.compactRowHeight; color: "#1b2024"
        T.ContextMenu.onRequested: p=>{
            const option=(name,label,group=false)=>Actions.item(label,()=>history.toggle(name),history.hidden.includes(name) ? "" : "✓",group)
            columns.Window.window.showMenu(columns,p,"History",[
                history.browser.head && Actions.item("Go to HEAD",()=>history.Window.window.command("head"),Commands.key("head")),
                history.browser.tracking && Actions.item("Go to upstream",()=>history.jumpTo(history.browser.tracking)),
                Actions.item("First parent only",()=>history.browser.historyOptions(!history.browser.firstParent,history.browser.topology),
                             history.browser.firstParent ? "✓" : "",true),
                Actions.item("Topological order",()=>history.browser.historyOptions(history.browser.firstParent,!history.browser.topology),
                             history.browser.topology ? "✓" : ""),
                option("commit","Commit ID",true),option("author","Author"),option("date","Date"),
                option("remotes","Remote branches",true),option("tags","Tags"),
                history.hidden.length && Actions.item("Restore columns and labels",()=>history.hidden=[],"",true)
            ])
        }
        Head { x: 10; text: "GRAPH" }
        Head { x: history.graph; text: "SUBJECT" }
        Head { visible: history.hashes>0; x: parent.width-history.columnInset-history.dates-history.authors-history.hashes; text: "COMMIT" }
        HoverHandler { id: legend }
        Tip {
            shown: legend.hovered; text: "Commit graph"
            detail: "Hover a dot, dotted guide or label to trace its path.\nSolid lines show ancestry. + marks a merge.\nGreen check   HEAD     Cloud   Remote branch\n↓   Incoming     ↑   Outgoing\n"+Commands.display("Ctrl+click")+" a second commit to compare"
        }
        Head { visible: history.authors>0; x: parent.width-history.columnInset-history.dates-history.authors; text: "AUTHOR" }
        Head { visible: history.dates>0; x: parent.width-history.columnInset-history.dates; text: "DATE" }
    }
    ListView {
        id: table
        readonly property int rowHeight: Materials.rowHeight
        readonly property var panel: history
        objectName: "history"
        anchors.fill: parent; anchors.topMargin: columns.y+columns.height; clip: true
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        property bool restoring: false
        property int pending: -1
        activeFocusOnTab: true
        onMovementStarted: pending=-1
        model: history.timeline
        currentIndex: history.browser.selected
        onContentYChanged: Qt.callLater(history.reportViewport)
        onHeightChanged: Qt.callLater(history.reportViewport)
        onCountChanged: Qt.callLater(history.reportViewport)
        function localKeys() {
            return [["History","Move through commits","↑ / ↓"],["History","Jump a page","Page Up / Page Down"],
                    ["History","First or last commit","Home / End"],["History","Follow parent",Commands.display("Alt+Down")],
                    ["History","Select commit range",Commands.extendClick],["History","Compare with selection",Commands.display("Ctrl+click")],["History","Open first changed file","Return"],
                    ["History","Copy summary",Commands.display("Ctrl+C")],["History","Commit menu","Menu / "+Commands.display("Shift+F10")]]
        }
        Keys.onPressed: event=>{
            if (event.matches(StandardKey.Copy)) {
                const c=history.browser.commit
                if (history.first>=0 && history.last>history.first) {
                    const ids=history.timeline.orderedIds(history.first,history.last)
                    if (ids.length) history.browser.copyCommits(ids,"summary")
                } else if (c.id) history.browser.copyText(c.id.slice(0,10)+" - "+c.subject)
            } else if (event.key===Qt.Key_Menu || (event.key===Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                if (currentItem) history.menu(currentItem,Qt.point(history.graph,24),history.browser.commit,currentIndex)
            } else if (event.key===Qt.Key_Down && (event.modifiers & Qt.AltModifier))
                history.jumpTo(history.browser.commit.parents?.[history.browser.parentIndex])
            else if (event.key===Qt.Key_Up) history.step(-1)
            else if (event.key===Qt.Key_Down) history.step(1)
            else if (event.key===Qt.Key_PageDown) history.step(Math.max(1,Math.floor(height/rowHeight)-1))
            else if (event.key===Qt.Key_PageUp) history.step(-Math.max(1,Math.floor(height/rowHeight)-1))
            else if (event.key===Qt.Key_Home) history.seek(0)
            else if (event.key===Qt.Key_End) history.seek(count-1)
            else return
            event.accepted=true
        }
        Keys.onReturnPressed: if (history.browser.files.length) { history.browser.compare(0); history.review() }
        delegate: HistoryRow { history: table.panel; width: table.width; height: table.rowHeight }
    }
    Rail {
        id: rail; objectName: "historyRail"; view: table
        onVerticalInput: history.cancelRestore()
        onScrollingChanged: if (scrolling) history.cancelRestore()
    }
    Key {
        anchors.centerIn: parent; visible: !!history.timeline?.problem
        text: "Retry loading history"; hint: history.timeline?.problem || ""
        onClicked: history.timeline.retry()
    }
    Label {
        visible: !history.browser.busy && !table.count
        anchors.centerIn: parent; text: history.browser.head ? "No matching commits" : "No commits yet"
        color: "#a8b2bc"
    }
}

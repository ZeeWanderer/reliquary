pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Layouts

Panel {
    id: history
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
    readonly property int graph: Math.max(60,tracks*laneSpacing+20)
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
    signal refMenu(Item owner,point at,var item)
    function badgeMenu(owner,p,ref) {
        if (ref.kind==="current") {
            const active=browser.refs.findIndex(r=>r.kind==="heads" && r.name===browser.headBranch)
            refMenu(owner,p,{id:active<0 ? "HEAD" : "heads/"+ref.name,name:ref.name,ref:active,active:true})
        } else refMenu(owner,p,{id:ref.kind+"/"+ref.name,name:ref.name,ref:ref.index})
    }
    function menu(owner,p,entry,index) {
        if (!entry.id) return
        const win=history.Window.window
        const work=browser.workspace
        const id=entry.id, other=browser.commit.id
        const range=includes(index) ? timeline.orderedIds(first,last) : []
        const target={id,subject:entry.subject}
        const active=browser.head===id, canWrite=!work.writing && !work.bare
        const copy=(title,value,key="",group=false)=>Actions.item(title,()=>browser.copyText(value),key,group)
        const prepare=(title,action,group=false,danger=false)=>Actions.item(title,()=>work.prepare(action,target),"",group,danger)
        win.showMenu(owner,p,range.length>1 ? range.length+" commits   ·   "+range[range.length-1].slice(0,8)+" → "+range[0].slice(0,8) :
                     id.slice(0,10)+"   "+entry.subject,[
            range.length>1 && Actions.item("Copy "+range.length+" commit IDs",()=>browser.copyText(range.join("\n"))),
            range.length>1 && Actions.item("Compare range endpoints",()=>{
                history.rangeEnd=-1
                browser.reveal(range[0],range[range.length-1])
            }),
            Actions.item("Open separate inspector",()=>win.inspect(entry,false)),
            !work.bare && Actions.item("Compare with working tree",()=>win.inspect(entry,true)),
            Actions.item("Review commit",()=>pick(index,false)),
            other && other!==id && other!==browser.head && Actions.item("Compare with selected",()=>browser.reveal(id,other),"Ctrl+click"),
            !active && browser.head && Actions.item("Compare with HEAD",()=>browser.reveal(id,browser.head),other===browser.head ? "Ctrl+click" : ""),
            Actions.item("Containing branches and tags…",()=>work.prepare("containing",target)),
            Actions.item("Save archive…",()=>win.saveRevision(id,"")),
            entry.fileAtCommit && Actions.item("Open "+entry.fileAtCommit,()=>win.showTree(index,entry.fileAtCommit)),
            entry.fileAtCommit && copy("Copy historical path",entry.fileAtCommit),
            Actions.item("Browse files here",()=>win.showTree(index),"Ctrl+B"),
            entry.parents?.length && Actions.item("Go to first parent",()=>jumpTo(entry.parents[0]),"Alt+↓"),
            Actions.item("History by this author",()=>browser.search("author",entry.author)),
            copy("Copy commit ID",id,"",true),
            copy("Copy subject",entry.subject),
            copy("Copy author",entry.author),
            copy("Copy author date",entry.authorDate),
            copy("Copy committer date",entry.commitDate),
            ...work.issueLinks((entry.subject || "")+(other===id ? "\n"+browser.message : "")).map(item=>Actions.item("Open "+item.label,()=>work.launch("issue",item.url))),
            ...win.objectActions("Commit",target),
            other===id && browser.message && copy("Copy message",entry.subject+"\n\n"+browser.message),
            !work.writing && browser.remotes.length && prepare("Push revision…","pushRevision",true),
            !work.writing && prepare("Create tag here…","tag",true),
            canWrite && prepare("Create branch here…","branch"),
            !work.writing && prepare("Add worktree here…","worktree"),
            canWrite && !active && prepare("Check out detached…","detach",true),
            canWrite && !active && prepare("Merge into current branch…","merge"),
            canWrite && !active && prepare("Rebase onto this commit…","rebase"),
            canWrite && (range.length>1 || !active) && Actions.item(range.length>1 ? "Cherry-pick "+range.length+" commits…" : "Cherry-pick…",
                ()=>work.prepare("cherry-pick",{id,ids:range.length>1 ? range : [id]})),
            canWrite && Actions.item(range.length>1 ? "Revert "+range.length+" commits…" : "Revert commit…",
                ()=>work.prepare("revert",{id,ids:range.length>1 ? range : [id]}),"",false,true),
            canWrite && browser.headBranch && entry.parents.length<2 && prepare("Interactive rebase from here…","interactive",true),
            canWrite && browser.headBranch && entry.parents.length<2 && prepare("Reword commit…","reword"),
            canWrite && browser.headBranch && entry.parents.length<2 && prepare("Drop commit…","dropCommit",false,true),
            canWrite && !active && prepare("Reset to this commit…","reset",false,true)
        ])
    }
    property int rangeEnd: -1
    readonly property int first: Math.min(browser.selected,rangeEnd)
    readonly property int last: Math.max(browser.selected,rangeEnd)
    function includes(index) { return first>=0 && index>=first && index<=last }
    function pick(index,compare,extend=false) {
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
        timeline.visit(Math.floor(y/32),Math.floor((y+table.height)/32),y)
    }
    function restore() {
        if (!timeline || !visible) return
        if (!table.restoring) { reportViewport(); return }
        rail.stop()
        table.forceLayout()
        rail.seek(timeline.offset())
        table.restoring=false
        reportViewport()
    }
    onVisibleChanged: if (visible) Qt.callLater(restore)
    Connections {
        target: history.browser
        function onRevealRow(row) {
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
        Key {
            visible: history.first>=0 && history.last>history.first
            text: (history.last-history.first+1)+" selected ×"; hint: "Clear commit range"
            onClicked: history.rangeEnd=-1
        }
        Legend { text: "History"; Layout.rightMargin: 4 }
        Key {
            objectName: "branchFocus"
            symbol: "filter"; lit: history.browser.branchFocused
            text: history.width<745 ? "" : history.browser.headBranch ? "Current branch" : "HEAD"
            enabled: !!history.browser.head
            Accessible.checkable: true
            Accessible.checked: lit
            readonly property string roots: (history.browser.headBranch || "HEAD")+
                (history.browser.tracking ? " and "+history.browser.upstream : "")
            hint: lit ? "Showing "+roots+" · Show all branches" : "Focus history on "+roots
            onClicked: history.browser.focusBranch(!lit)
        }
        Item { Layout.fillWidth: true }

        Readout {
            id: totalsScreen
            visible: !!delta.text || total.available
            Layout.preferredWidth: indicators.implicitWidth+20
            Layout.preferredHeight: 26
            Layout.rightMargin: 4
            Row {
                id: indicators
                anchors.centerIn: parent; spacing: 12
                Label {
                    id: delta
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
                    readonly property bool available: history.width>716 && (history.timeline?.total ?? -1)>=0
                    visible: available
                    readonly property int count: history.timeline?.total ?? 0
                    text: count.toLocaleString(Qt.locale(),"f",0)+(count===1 ? " commit" : " commits")
                    font.pixelSize: 12; mono: true; color: totalsScreen.ink
                }
            }
        }
        Field {
            id: match
            objectName: "search"
            Layout.preferredWidth: Math.min(280,history.width*0.38); Layout.minimumWidth: 94
            placeholderText: history.searched ? history.browser.scope : "Find message or ID   ↵"
            onAccepted: {
                const term=text.trim()
                if (term) history.browser.search(/^[0-9a-f]{7,64}$/i.test(term) ? "id" : "message",term)
                else if (history.searched) history.browser.clearSearch()
            }
            Keys.onEscapePressed: { clear(); table.forceActiveFocus() }
        }
        Key { visible: history.searched; symbol: "close"; hint: "Clear history search"; onClicked: history.browser.clearSearch() }
    }
    component Head: Label {
        font.weight: Font.Black; font.letterSpacing: 1; color: "#b3bdc9"; font.pixelSize: 10; height: 30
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
        width: parent.width; height: 30; color: "#1b2024"
        T.ContextMenu.onRequested: p=>{
            const option=(name,label,group=false)=>Actions.item(label,()=>history.toggle(name),history.hidden.includes(name) ? "" : "✓",group)
            columns.Window.window.showMenu(columns,p,"History",[
                history.browser.head && Actions.item("Go to HEAD",()=>history.Window.window.command("head"),"Ctrl+H"),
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
            detail: "Green check   HEAD     Amber   Selection\n+   Merge     Cloud   Remote branch\n↓   Incoming     ↑   Outgoing\nCtrl+click a second commit to compare"
        }
        Head { visible: history.authors>0; x: parent.width-history.columnInset-history.dates-history.authors; text: "AUTHOR" }
        Head { visible: history.dates>0; x: parent.width-history.columnInset-history.dates; text: "DATE" }
    }
    ListView {
        id: table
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
                    ["History","First or last commit","Home / End"],["History","Follow parent","Alt+Down"],
                    ["History","Select commit range","Shift+click"],["History","Compare with selection","Ctrl+click"],["History","Open first changed file","Return"],
                    ["History","Copy summary","Ctrl+C"],["History","Commit menu","Menu / Shift+F10"]]
        }
        Keys.onPressed: event=>{
            if (event.matches(StandardKey.Copy)) {
                const c=history.browser.commit
                if (c.id) history.browser.copyText(c.id.slice(0,10)+" - "+c.subject)
            } else if (event.key===Qt.Key_Menu || (event.key===Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                if (currentItem) history.menu(currentItem,Qt.point(history.graph,24),history.browser.commit,currentIndex)
            } else if (event.key===Qt.Key_Down && (event.modifiers & Qt.AltModifier))
                history.jumpTo(history.browser.commit.parents?.[history.browser.parentIndex])
            else if (event.key===Qt.Key_Up) history.step(-1)
            else if (event.key===Qt.Key_Down) history.step(1)
            else if (event.key===Qt.Key_PageDown) history.step(Math.max(1,Math.floor(height/32)-1))
            else if (event.key===Qt.Key_PageUp) history.step(-Math.max(1,Math.floor(height/32)-1))
            else if (event.key===Qt.Key_Home) history.seek(0)
            else if (event.key===Qt.Key_End) history.seek(count-1)
            else return
            event.accepted=true
        }
        Keys.onReturnPressed: if (history.browser.files.length) { history.browser.compare(0); history.review() }
        delegate: HistoryRow { history: table.panel; width: table.width }
    }
    Rail { id: rail; objectName: "historyRail"; view: table }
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

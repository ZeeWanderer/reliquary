pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Controls.Basic as Controls

Panel {
    id: nav
    required property var browser
    readonly property string project: browser.workspace.root
    readonly property string query: filter.text.trim().toLowerCase()
    readonly property var groups: browser.disclosures
    readonly property bool observing: visible && !!project && Window.visibility!==Window.Hidden && Window.visibility!==Window.Minimized
    property var positions: ({})
    property string owner: ""
    property string cursor: "All branches"
    function restore() {
        if (owner!==project) {
            if (owner) positions[owner]={text:filter.text,cursor}
            owner=project
            cursor=positions[owner]?.cursor || "All branches"
            filter.text=positions[owner]?.text || ""
        }
        Qt.callLater(request)
    }
    function request() {
        for (const id of ["worktrees","submodules"])
            browser.requestSection(id,observing,!!query || !!groups[id])
    }
    onObservingChanged: Qt.callLater(request)
    onQueryChanged: Qt.callLater(request)
    Connections {
        target: nav.browser
        function onProjectChanged() { nav.restore() }
        function onRefreshSections() { nav.request() }
    }
    function locateHead() {
        const name=browser.headBranch
        if (!name) return
        const id="heads/"+name
        if (!matches(id+" "+name)) filter.clear()
        if (groups.heads===false) browser.disclose("heads",true)
        if (groups.treeRefs) {
            let prefix="folder/heads"
            for (const folder of name.split("/").slice(0,-1)) {
                prefix+="/"+folder
                if (groups[prefix]===false) browser.disclose(prefix,true)
            }
        }
        const index=list.entries.findIndex(r=>r.id===id)
        if (index<0) return
        cursor=id
        list.positionViewAtIndex(index,ListView.Contain)
    }
    function matches(text) { return !query || text.toLowerCase().includes(query) }
    function addGroup(data,id,name,items,initial=false,indent=0,state=null) {
        const show=!!query || (groups[id] ?? initial)
        const total=items?.length ?? state?.count
        const count=total===undefined ? "" : String(total)+(state?.truncated ? "+" : "")
        data.push({id,name,group:true,show,count,indent})
        if (!show) return false
        const message=state?.loading ? "Loading…" : state?.error || ""
        if (message) data.push({id:id+"/state",name:message,note:true,indent:indent+1})
        return !message
    }
    function referenceRows() {
        let data=[]
        const entry=(id,name,ref,indent=0,active=false)=>{
            if (matches(id+" "+name)) data.push({id,name,ref,indent,active})
        }
        entry("All branches","All branches",-2)
        entry("HEAD","HEAD only",-1)
        const local=[],tags=[],remote=new Map()
        for (const name of browser.remotes) remote.set(name,[])
        const names=browser.remotes.slice().sort((a,b)=>b.length-a.length)
        browser.refs.forEach((item,i)=>{
            const row={id:item.kind+"/"+item.name,name:item.name,ref:i}
            if (item.kind==="heads") local.push(row)
            else if (item.kind==="tags") tags.push(row)
            else {
                const group=names.find(n=>item.name.startsWith(n+"/")) || item.name.split("/")[0]
                if (!remote.has(group)) remote.set(group,[])
                row.name=item.name.slice(group.length+1)
                remote.get(group).push(row)
            }
        })
        const catalog=(rows,level,root)=>{
            const seen=new Set(), closed=new Set()
            if (groups.sortRefs) rows.sort((a,b)=>a.name.localeCompare(b.name,undefined,{numeric:true,sensitivity:"base"}))
            for (const item of rows) {
                if (!matches(item.id+" "+item.name)) continue
                const active=item.id==="heads/"+browser.headBranch
                const parts=groups.treeRefs ? item.name.split("/") : [item.name]
                const leaf=parts.pop()
                let prefix=root,hidden=false
                for (let i=0;i<parts.length;++i) {
                    prefix+="/"+parts[i]
                    if (!seen.has(prefix)) {
                        seen.add(prefix)
                        if (!addGroup(data,"folder/"+prefix,parts[i],null,true,level+i)) closed.add(prefix)
                    }
                    if (closed.has(prefix)) {hidden=true;break}
                }
                if (!hidden) entry(item.id,leaf,item.ref,level+parts.length,active)
            }
        }
        const pins=local.concat(...Array.from(remote.values())).filter(item=>groups["pin/"+item.id])
        if (addGroup(data,"pins","Pinned branches",pins,pins.length>0))
            for (const item of pins) entry("pin/"+item.id,item.id.slice(item.id.indexOf("/")+1),item.ref,1,item.id==="heads/"+browser.headBranch)
        if (addGroup(data,"heads","Local branches",local,true)) catalog(local,1,"heads")
        if (addGroup(data,"remotes","Remotes",Array.from(remote.keys()),true))
            for (const [name,items] of remote) {
                if (query && !matches(name) && !items.some(r=>matches(r.id))) continue
                if (addGroup(data,"remote/"+name,name,items,false,1))
                    catalog(items,2,"remote/"+name)
            }
        if (addGroup(data,"tags","Tags",tags)) catalog(tags,1,"tags")
        if (browser.refsTruncated) data.push({id:"cap",name:"First 4,096 refs shown",note:true,indent:0})
        return data
    }
    function checkoutRows() {
        const data=[]
        for (const id of ["worktrees","submodules"]) {
            const state=browser.sections[id]
            if (!addGroup(data,id,id==="worktrees" ? "Worktrees" : "Submodules",state?.rows,false,0,state)) continue
            for (const item of state?.rows || []) {
                if (matches(item.name+" "+item.detail))
                    data.push(Object.assign({},item,{id:id+"/"+item.name,indent:1}))
            }
            if (state?.truncated) data.push({id:id+"/cap",name:"First 512 shown",note:true,indent:1})
        }
        return data
    }
    signal command(string action)
    property var comparison: null
    onProjectChanged: comparison=null
    function menu(owner,p,row) {
        const branch=menuFor(row,false)
        const menu=nav.Window.window.showMenu(owner,p,branch.name,branch.items)
        branch.opened(menu)
    }
    function menuFor(row,embedded) {
        const work=browser.workspace
        const ref=browser.refs[row.ref]
        const local=ref?.kind==="heads", current=local && row.active
        const remote=row.id.startsWith("remote/") ? row.id.slice(7) : ""
        const name=ref?.name || row.name
        const oid=ref?.id || (row.ref===-1 ? browser.head : "")
        const write=!work.writing && !work.bare
        const from=ref?.kind==="remotes" && browser.remotes.slice().sort((a,b)=>b.length-a.length)
            .find(r=>ref.name.startsWith(r+"/"))
        const modulePath=row.id.startsWith("submodules/") && row.relative
        const manageModule=modulePath && write && (!row.path || !browser.tabs.includes(row.path))
        const full=ref && ref.kind+"/"+ref.name
        const includesRef=full && browser.filters.includes(full)
        const excludesRef=full && browser.filters.includes("^"+full)
        const pin=ref && ref.kind!=="tags" ? "pin/"+ref.kind+"/"+ref.name : ""
        const layout=["heads","remotes","tags"].includes(row.id)
        const linked=row.path && row.id.startsWith("worktrees/") && !row.current
        const elsewhere=local && !current && ref.checkout
        const tracking=from ? {tracking:name,suggest:name.slice(from.length+1)} : {}
        const prepare=(verb)=>work.prepare(verb,{id:oid,subject:name,branch:name,remote,tag:ref?.kind==="tags" ? name : "",path:modulePath || row.path || ""})
        const admin=(condition,verb,title,danger=false,group=false)=>condition && !work.writing &&
            Actions.item(title+"…",()=>prepare(verb),"",group,danger)
        const base=comparison
        const items=[
            row.group && !query && Actions.item(row.show ? "Collapse" : "Expand",()=>choose(row)),
            layout && Actions.item(groups.treeRefs ? "Flat names" : "Group by folder",()=>browser.disclose("treeRefs",!groups.treeRefs)),
            layout && Actions.item(groups.sortRefs ? "Git order" : "Natural sort",()=>browser.disclose("sortRefs",!groups.sortRefs)),
            ref && Actions.item("Include in history",()=>browser.filterRef(full,includesRef ? 0 : 1),includesRef ? "✓" : ""),
            ref && Actions.item("Exclude from history",()=>browser.filterRef(full,excludesRef ? 0 : -1),excludesRef ? "✓" : ""),
            pin && Actions.item(groups[pin] ? "Unpin branch" : "Pin branch",()=>browser.disclose(pin,!groups[pin])),
            admin(write && row.id==="submodules","moduleAdd","Add submodule"),
            modulePath && Actions.item("Pointer history",()=>browser.search("path",modulePath)),
            admin(manageModule,"moduleUpdate",row.path ? "Update submodule" : "Initialize submodule"),
            admin(manageModule,"moduleURL","Change module URL"),
            admin(manageModule && row.path,"moduleLocalURL","Sync local URL"),
            admin(manageModule,"moduleBranch","Set tracked branch"),
            admin(manageModule,"moduleMove","Move submodule"),
            admin(manageModule && row.path,"moduleDeinit","Deinitialize submodule",true,true),
            admin(manageModule,"moduleDelete","Remove submodule",true),
            row.path && Actions.item(row.id.startsWith("submodules/") ? "Open submodule" : "Open worktree",()=>browser.visitProject(row.path)),
            admin(row.id==="worktrees","workPrune","Prune expired registrations",true),
            admin(linked && !row.locked,"lockWorktree","Lock worktree"),
            admin(linked && row.locked,"unlockWorktree","Unlock worktree"),
            admin(linked && !row.locked && !browser.tabs.includes(row.path),"workRemove","Remove worktree",true),
            !embedded && oid && Actions.item("Locate in history",()=>browser.reveal(oid)),
            row.ref!==undefined && Actions.item(row.ref===-2 ? "Show all branches" : "Filter to this history",()=>choose(row)),
            !embedded && oid && browser.head && oid!==browser.head && Actions.item("Compare with HEAD",()=>browser.reveal(oid,browser.head)),
            !embedded && oid && Actions.item("Compare revisions…",()=>nav.Window.window.compareRevisions(
                {id:oid,ref:ref ? ref.kind+"/"+name : "",base})),
            oid && Actions.item(base?.id===oid ? "Clear comparison base" : "Mark as comparison base",
                               ()=>nav.comparison=base?.id===oid ? null : {id:oid,name,ref:ref ? ref.kind+"/"+name : ""}),
            oid && base && base.id!==oid && Actions.item("Compare with "+base.name,()=>nav.Window.window.compareRevisions({id:oid,ref:ref ? ref.kind+"/"+name : "",base})),
            elsewhere && Actions.item("Open worktree",()=>browser.visitProject(elsewhere),"",true),
            from && write && Actions.item("Check out tracking branch…",()=>work.prepare("branch",Object.assign({id:oid,subject:name},tracking)),"",true),
            write && local && !current && !elsewhere && Actions.item("Switch to this branch…",()=>prepare("switch"),"",true),
            !embedded && write && oid && Actions.item("Create branch here…",()=>prepare("branch")),
            !embedded && !work.writing && oid && Actions.item("Create tag here…",()=>prepare("tag")),
            !work.writing && oid && !elsewhere && (!embedded || from || (local && !current)) &&
                Actions.item("Add worktree here…",()=>work.prepare("worktree",Object.assign({id:oid,subject:name,existing:local && !current ? name : ""},tracking))),
            !embedded && write && oid && oid!==browser.head && Actions.item("Merge into current branch…",()=>prepare("merge")),
            !embedded && write && oid && oid!==browser.head && Actions.item("Rebase onto this commit…",()=>prepare("rebase")),
            !work.writing && remote && Actions.item("Fetch from "+remote+"…",()=>prepare("fetch"),"",true),
            row.id==="remotes" && !work.writing && Actions.item("Add remote…",()=>nav.command("remote")),
            row.id==="heads" && write && browser.head && Actions.item("Create branch at HEAD…",()=>work.prepare("branch",{id:browser.head,subject:browser.branch})),
            admin(remote,"remoteEdit","Edit remote",false,true),
            admin(remote,"pushURL","Change push URL"),
            admin(remote,"remotePrune","Review stale tracking refs"),
            admin(remote,"remoteDelete","Remove remote",true),
            admin(local,"setTracking","Set upstream",false,true),
            current && write && Actions.item("Pull…",()=>nav.command("pull")),
            from && write && browser.headBranch && Actions.item("Pull into "+browser.headBranch+"…",
                ()=>work.prepare("pull",{remote:from,branch:ref.name.slice(from.length+1),id:oid})),
            local && !current && !work.writing && browser.remotes.length &&
                Actions.item("Fetch into "+name+"…",()=>work.prepare("fetchInto",{into:name,id:oid})),
            ref?.kind==="tags" && !work.writing && browser.remotes.length &&
                Actions.item("Push tag…",()=>work.prepare("pushTag",{tag:name,id:oid})),
            ref?.kind==="tags" && Actions.item("Save archive…",()=>nav.Window.window.saveRevision(oid,"")),
            local && !work.writing && Actions.item("Push…",()=>work.prepare("push",{source:name,id:oid})),
            current && write && browser.tracking && browser.tracking!==oid &&
                Actions.item("Fast-forward to upstream…",()=>work.prepare("merge",{id:browser.tracking,subject:ref.trackingRef,fastForward:true})),
            admin(write && local && !current && !elsewhere && ref.trackingRef && browser.refs.some(r=>r.kind==="remotes" && r.name===ref.trackingRef && r.id!==oid),"fastForward","Fast-forward to upstream"),
            admin(write && local && !elsewhere && ref.flow,"finishFlow","Finish "+ref?.flow,false,true),
            admin(write && local && !elsewhere,"rename","Rename local branch",false,true),
            admin(local,"branchDescription","Branch description"),
            admin(write && local && !current && !elsewhere && browser.head,"resetOther","Reset branch",true),
            admin(write && local && !current && !elsewhere,"branchDelete","Delete merged branch",true),
            from && !work.writing && Actions.item("Delete remote branch…",()=>work.prepare("deleteRemoteBranch",
                {id:oid,remote:from,branch:tracking.suggest}),"",true,true),
            admin(ref?.kind==="tags","deleteTag","Delete local tag",true,true),
            ...(remote ? nav.Window.window.objectActions("Remote",{remote}) : []),
            ...(oid && ref ? nav.Window.window.objectActions(ref.kind==="tags"?"Tag":"Branch",
                Object.assign({id:oid,ref:"refs/"+ref.kind+"/"+name},ref.kind==="tags"?{tag:name}:{branch:name})) : []),
            ref && Actions.item("Copy name",()=>browser.copyText(name),"",true),
            !embedded && oid && Actions.item("Copy commit ID",()=>browser.copyText(oid)),
            row.path && Actions.item("Copy path",()=>browser.copyText(row.path))
        ]
        return {name,items,opened:menu=>{
            if (remote || from) nav.Window.window.remoteActions(menu,remote || from,tracking.suggest || "")
            else if (local && ref.trackingRef) {
                const upstream=browser.remotes.slice().sort((a,b)=>b.length-a.length)
                    .find(r=>ref.trackingRef.startsWith(r+"/"))
                if (upstream && browser.refs.some(r=>r.kind==="remotes" && r.name===ref.trackingRef))
                    nav.Window.window.remoteActions(menu,upstream,ref.trackingRef.slice(upstream.length+1),name)
            }
        }}
    }
    function choose(row,expand) {
        if (!row) return
        cursor=row.id
        list.forceActiveFocus()
        if (row.group) {
            if (query) return
            browser.disclose(row.id,expand ?? !row.show)
            request()
        } else if (row.ref!==undefined) browser.browse(row.ref)
        else if (row.path) browser.visitProject(row.path)
    }
    titleBar: Legend { x: 10; y: 8; text: "Repository"; width: Math.min(149,nav.width-20) }
    Field {
        id: filter
        objectName: "filterRefs"
        x: 10; y: 10; width: parent.width-20; placeholderText: "Filter repository"
        Keys.onEscapePressed: clear()
        Keys.onDownPressed: list.forceActiveFocus()
        onAccepted: nav.choose(list.entries.find(r=>!r.group && !r.note && (r.ref!==undefined || r.path)))
    }
    ListView {
        id: list
        objectName: "navigation"
        anchors.fill: parent; anchors.topMargin: 51
        clip: true; boundsBehavior: Flickable.StopAtBounds; keyNavigationEnabled: false
        // A changed tip or a fresh scan of the same worktrees updates
        // the existing rows without displacing keyboard focus or the rail.
        // Asynchronous count arrivals must not regroup and sort the ref list.
        readonly property var referenceEntries: nav.referenceRows()
        readonly property var entries: referenceEntries.concat(nav.checkoutRows())
        model: entries.length
        currentIndex: Math.max(0,entries.findIndex(r=>r.id===nav.cursor))
        activeFocusOnTab: true
        function localKeys() {
            return [["References","Previous or next entry","↑ / ↓"],["References","Collapse or expand group","← / →"],
                    ["References","Open selection","Return / Space"],["References","Entry menu","Menu"]]
        }
        Keys.onUpPressed: if (currentIndex>0) nav.cursor=entries[currentIndex-1].id
        Keys.onDownPressed: if (currentIndex+1<count) nav.cursor=entries[currentIndex+1].id
        Keys.onRightPressed: if (entries[currentIndex]?.group) nav.choose(entries[currentIndex],true)
        Keys.onLeftPressed: if (entries[currentIndex]?.group) nav.choose(entries[currentIndex],false)
        Keys.onReturnPressed: nav.choose(entries[currentIndex])
        Keys.onMenuPressed: if (currentItem) nav.menu(currentItem,Qt.point(20,24),entries[currentIndex])
        Keys.onSpacePressed: nav.choose(entries[currentIndex])
        delegate: Controls.AbstractButton {
            id: row
            readonly property var modelData: list.entries[index] || {id:"",name:"",indent:0}
            required property int index
            objectName: "nav-"+modelData.id
            readonly property bool selected: modelData.id===nav.browser.reference
            readonly property bool heading: !!modelData.group
            readonly property bool section: heading && modelData.indent===0
            readonly property bool remote: modelData.id.startsWith("remote/")
            readonly property bool folder: modelData.id.startsWith("folder/")
            readonly property bool child: modelData.indent>0
            readonly property string glyph: {
                if (modelData.note) return ""
                if (remote) return "remote"
                if (folder) return "folder"
                if (modelData.active) return "current"
                if (modelData.id.startsWith("remotes/") || modelData.id.startsWith("pin/")) return "heads"
                return modelData.id.split("/")[0]
            }
            readonly property color ink: selected ? "#ffca7c" : modelData.active ? "#89e5c3" :
                (remote || glyph==="remotes") ? "#a8cfe8" : glyph==="tags" ? "#cab7e0" :
                section ? "#e2dbc6" : "#99a5b3"
            readonly property bool available: heading || modelData.ref!==undefined || !!modelData.path || !!modelData.relative
            width: listRail.rowWidth; height: modelData.detail ? 48 : heading ? Materials.pathHeight : Materials.compactRowHeight
            padding: 0; focusPolicy: Qt.NoFocus
            Accessible.name: modelData.name+" "+(modelData.detail || modelData.count || "")
            Accessible.role: heading ? Accessible.Button : Accessible.ListItem
            Accessible.expanded: !!modelData.show
            Tip { shown: row.hovered; text: row.Accessible.name }
            T.ContextMenu.onRequested: p=>nav.menu(row,p,modelData)
            onClicked: nav.choose(modelData)
            background: Rectangle {
                color: row.selected ? "#473a29" : row.hovered && row.available ? "#30373e" :
                       row.heading ? "#232a30" : "#151b1e"
                Rectangle {
                    visible: row.section
                    anchors.fill: parent
                    id: face
                    readonly property color base: nav.skin?.Toolbar || "#45464e"
                    gradient: Gradient {
                        GradientStop { position: 0; color: Qt.lighter(face.base,row.down ? 0.76 : row.hovered ? 1.26 : 1.07) }
                        GradientStop { position: 1; color: Qt.darker(face.base,row.down ? 1.22 : 1.53) }
                    }
                    Rectangle { y: 1; width: parent.width; height: 1; color: row.down ? "#68000000" : "#33ffffff" }
                    Rectangle { width: parent.width; height: 1; color: "#13161b" }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: "#090c0f" }
                }
                Rectangle {
                    visible: row.child
                    x: 15+(row.modelData.indent-1)*14; width: 1; height: parent.height
                    color: row.selected ? "#8c7149" : "#374147"
                    Rectangle { y: Math.floor(parent.height/2); width: 7; height: 1; color: parent.color }
                }
                Rectangle {
                    visible: list.activeFocus && list.currentIndex===row.index
                    anchors.fill: parent; color: "transparent"; border.color: "#e2ac60"
                }
            }
            contentItem: Item {
                Rectangle {
                    id: hinge
                    x: row.section ? (row.width<197 ? 4 : 7) : (row.width<197 ? 16 : 24)+(row.modelData.indent-1)*14
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.heading
                    width: 16; height: 16; radius: 3
                    color: row.section ? "#171c20" : "transparent"
                    border.color: row.section ? "#111417" : "transparent"
                    Label {
                        anchors.centerIn: parent
                        text: row.modelData.show ? "▾" : "▸"
                        color: row.modelData.show ? "#ffbe65" : "#bcc2c9"
                        font.pixelSize: 14
                    }
                }
                RefMark {
                    id: marker
                    visible: !!row.glyph
                    x: row.heading ? hinge.x+hinge.width+(row.width<197 ? 3 : 6) : row.child ? 25+(row.modelData.indent-1)*14 : 9
                    anchors.verticalCenter: parent.verticalCenter
                    kind: row.glyph; strokeColor: row.ink
                }
                Label {
                    id: name
                    x: marker.x+(marker.visible ? (row.width<197 ? 19 : 23) : 0); width: Math.max(0,parent.width-x-amount.width-10)
                    height: row.modelData.detail ? 26 : parent.height
                    text: row.section && row.width<211 ? ({"heads":"Local","pins":"Pinned"})[row.modelData.id] || row.modelData.name : row.modelData.name
                    elide: Text.ElideMiddle
                    font.pixelSize: row.section ? (row.width<197 ? 10 : 12) : row.heading ? 13 : Materials.uiSize
                    font.capitalization: row.section ? Font.AllUppercase : Font.MixedCase
                    font.letterSpacing: row.section && row.width>=197 ? 0.6 : 0
                    font.weight: row.section ? Font.Black : row.selected || row.heading ? Font.Bold : Font.Normal
                    color: row.selected || row.modelData.active || row.remote ? row.ink :
                           !row.available ? "#9ba6b3" : row.section ? "#f0ecdf" : "#d4dae1"
                }
                Label {
                    x: name.x; width: name.width; y: 25; text: row.modelData.detail || ""
                    font.pixelSize: 12; color: "#abb6c3"
                }
                Loader {
                    id: amount
                    active: row.heading && !row.folder
                    anchors.right: parent.right; anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: active ? (row.width<197 ? 30 : 40) : 0; height: 21
                    sourceComponent: Meter {
                        objectName: "countLens-"+row.modelData.id
                        labelName: "count-"+row.modelData.id
                        text: row.modelData.count || ""
                    }
                }
            }
        }
    }
    Rail { id: listRail; view: list }
}

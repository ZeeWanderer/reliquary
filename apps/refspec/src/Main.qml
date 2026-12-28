pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Templates as T
import "Actions.js" as Actions
import "Commands.js" as Commands
import QtQuick.Layouts
import QtQuick.Dialogs
import QtCore
import QtQuick.Controls.Basic as Controls
import Reliquary.Desktop

RefspecWindow {
    id: win
    required property var browser
    required property bool rememberWindow
    readonly property bool opened: browser.current >= 0
    readonly property var work: browser.workspace
    readonly property bool history: work.section==="dashboard"
    readonly property bool comparing: history && dashboard.focused
    property bool diffPrompt: false
    blockHelp: popup
    readonly property bool popup: sets.showing || referenceVisible || diffPrompt || menuVisible || syncBox.showing || sheet.showing || viewer.showing || chooser.showing || collection.showing || switcher.showing
    // Keep this binding live through cold startup. Saving a layout before
    // disk responds adds it to the on-disk catalogue once that arrives.
    property var savedLayouts: ({})
    readonly property var layouts: {
        let previous = {}
        if (rememberWindow) {
            try { previous = JSON.parse(layout.copies || "{}") } catch (_) {}
        }
        return Object.assign({}, previous, savedLayouts)
    }
    property var undoLayout: ({})
    property string closedPath: ""
    // Gate only the visual signal. Commands still lock immediately.
    readonly property bool reading: work.busy || browser.busy
    readonly property bool pending: work.writing || (reading && !readDelay.running)
    onReadingChanged: if (reading) readDelay.restart(); else readDelay.stop()
    Timer { id: readDelay; interval: 160 }
    readonly property var incident: work.incidents[work.root] || ({})
    readonly property string failure: work.error || browser.error || incident.summary || ""
    function tabTitle(path) {
        const owner=browser.tabOwners[path]
        const name=path.split("/").pop() || "/"
        return (owner ? owner+": "+name : name).replace(/[\r\n]+/g," ")
    }
    function focusWorkspace() {
        if (opened && history) dashboard.focusTable()
        else if (!opened && welcome.item) welcome.item.focusSearch()
        else operations.forceActiveFocus()
    }
    function ratios() {
        return {page:work.section,left:dashboard.leftRatio,right:dashboard.rightRatio,details:dashboard.detailsRatio,
                local:working.ratio,groups:working.groups,compose:working.compose}
    }
    function applyLayout(data) {
        dashboard.leftRatio=data.left ?? 0.18; dashboard.rightRatio=data.right ?? 0.27
        dashboard.detailsRatio=data.details ?? 0.51
        working.ratio=data.local ?? 0.25; working.groups=data.groups ?? 0.5; working.compose=data.compose ?? 0.27
        if (data.page) command(data.page)
    }
    function layoutAction(op,name) {
        if (op==="saveLayout" && name.trim()) savedLayouts=Object.assign({},savedLayouts,{[name.trim()]:ratios()})
        if (op==="loadLayout") applyLayout(layouts[name])
        if (op==="resetLayout" || op==="resetPages") {
            undoLayout=ratios()
            const previous=ratios()
            if (op==="resetPages") applyLayout({page:"dashboard"})
            else if (history) applyLayout({local:previous.local,groups:previous.groups,compose:previous.compose})
            else applyLayout({left:previous.left,right:previous.right,details:previous.details})
        }
        if (op==="undoLayout") { applyLayout(undoLayout); undoLayout={} }
    }
    function closeTab(index) {
        if (work.locked(browser.tabs[index])) return
        closedPath=browser.tabs[index]
        browser.closeTab(index)
    }
    Loader {
        id: preferences
        active: false
        sourceComponent: PreferencesWindow {
            work: win.work; host: win
            onClosing: Qt.callLater(() => {
                if (!win.visible) return
                win.requestActivate()
                if (!win.opened && welcome.item) welcome.item.focusSearch()
            })
        }
    }
    property string treeTarget: ""
    property string treePath: ""
    function showTree(index,path="") {
        treePath=path
        const id=browser.history.row(index).id
        if (!id) return
        treeTarget=id
        if (browser.selected!==index) browser.select(index)
        else if (!browser.busy) { treeTarget=""; command("tree") }
    }
    function stashPaths(paths) { sheet.get().form("stashPaths",{paths}) }
    function savePatches(ids) { saveRevision(ids[0],"",false,ids) }
    function saveRevision(id,path,stash=false,patches=[]) {
        const dialog=exporter.get()
        dialog.root=work.root
        dialog.oid=id
        dialog.path=path
        dialog.stash=stash
        dialog.patches=patches
        dialog.open()
    }
    PopupLoader {
        id: exporter
        sourceComponent: FileDialog {
            objectName: "revisionSave"
            property string root
            property string oid
            property string path
            property bool stash
            property var patches: []
            readonly property bool patch: stash || patches.length>0
            title: patches.length ? (patches.length>1 ? "Save "+patches.length+" commits as a patch series" : "Save patch for "+oid.slice(0,12)) :
                   stash ? "Export stash with untracked files" : path ? "Save "+path : "Archive "+oid.slice(0,12)
            fileMode: FileDialog.SaveFile
            defaultSuffix: patch ? "patch" : path ? "" : "zip"
            nameFilters: patch ? ["Git patch (*.patch *.diff)"] : path ? ["All files (*)"] : ["Repository archive (*.zip *.tar *.tar.gz)"]
            onAccepted: patches.length ? win.browser.savePatches(root,patches,selectedFile) :
                        stash ? win.browser.saveStash(root,oid,selectedFile) : win.browser.saveRevision(root,oid,path,selectedFile,false)
        }
    }
    Component { id: inspector; InspectorWindow {} }
    function inspect(record,working,files=false,path="") {
        const model=browser.inspector(record,working)
        if (model) inspector.createObject(win,{browser:model,working,files,initialFile:path})
    }
    function applicationMenu() {
        const entries=[]
        for (const group of Commands.application) {
            for (const id of group) {
                const option=Actions.item(Commands.label(id),()=>win.command(id),Commands.key(id),id===group[0])
                entries.push(option)
            }
        }
        showMenu(menuKey,Qt.point(0,menuKey.height+4),"",entries)
    }
    function editAction(uid="") {
        preferences.active=true
        preferences.item.editAction(uid,!!work.prefs.localActions)
    }
    function objectActions(scope,target) {
        if (work.writing || !opened) return []
        const owner=work.root
        return (work.prefs.actions || []).filter(item=>item.scope===scope)
            .map((item,i)=>Actions.item(item.label+"…",()=>{ if (work.root===owner) work.prepare("runAction",Object.assign({custom:item},target)) },"",!i))
    }
    function remoteActions(menu,name,source="",local="") { bar.remoteActions(menu,name,source,local) }
    function compareRevisions(pair) {
        command("dashboard")
        sheet.get().form("compare",pair)
    }
    function propose(target) { sheet.get().form("createPR",target) }
    function settings(repo,remote="",category="") {
        preferences.active=true
        preferences.item.present(repo,remote,category)
    }
    property string publishing: ""
    property string publishHead: ""
    function commitAndPush() {
        if (!opened || work.writing || !browser.headBranch) return
        publishing=work.root
        publishHead=browser.head
        work.run("commit")
        if (!work.writing) publishing=""
    }
    function command(action) {
        if (action==="newAction") { editAction(); return }
        if (action==="quit") { close(); return }
        if (action==="shortcuts" || action==="ssh" || action==="about") {
            showReference(action,browser)
            return
        }
        if (action==="configFolder" || action==="cacheFolder") {
            browser.openAppFolder(action==="cacheFolder")
            return
        }
        if (action==="settings" || action==="repoSettings") {
            settings(action==="repoSettings")
            return
        }
        if (action==="workspaces") { sets.get().open(); return }
        if (action==="repositories") {
            if (opened) collection.get().open()
            else welcome.item.begin()
            return
        }
        if (action==="open") { chooser.open(); return }
        if (["dashboard","changes","stashes"].includes(action)) {
            dashboard.leaveFocus()
            work.show(action)
            return
        }
        if (action==="refresh") {
            if (history) browser.refresh()
            else work.refresh()
        } else if (action==="head") { command("dashboard"); dashboard.goToHead() }
        else if (action==="focusBranch") { command("dashboard"); browser.focusBranch(!browser.branchFocused) }
        else if (action==="branch") {
            if (browser.head) work.prepare(action,{id:browser.head,subject:"HEAD · "+browser.branch})
        }
        else if (action==="tools") bar.openExternally()
        else if (action==="copy") browser.copyId()
        else if (action==="reopen") { if (closedPath) browser.open(closedPath) }
        else if (action==="closeRight" || action==="closeOthers") {
            for(let i=browser.tabs.length-1;i>=0;--i)
                if (i>browser.current || (i!==browser.current && action==="closeOthers")) closeTab(i)
        } else if (action==="moveLeft" || action==="moveRight") browser.moveTab(browser.current,browser.current+(action==="moveLeft"?-1:1))
        else if (["editor","terminal","folder"].includes(action)) work.launch(action,action==="editor" && work.section==="changes" ? work.files[Actions.fileIndex(work)]?.name || "" : "")
        else if (action==="tree" || action==="blameFile") {
            if (browser.busy || browser.selected<0) return
            command("dashboard")
            const tree=viewer.get()
            tree.blameFirst=action==="blameFile"
            tree.initialFile=treePath
            treePath=""
            tree.open()
        }
        else if (["search","palette","log","init","clone","pages","saveLayout","actions","apply","pop","drop","clearStash","fromStash",
                  "resolved","continue","abort","skip","discard","trash","ignore","mergetool","compare","ours","theirs"].includes(action)) {
            if(action==="compare" || action==="search") command("dashboard")
            sheet.get().form(action)
        } else work.prepare(action,{id:commit.id || "",subject:commit.subject || ""})
    }
    Connections {
        target: win.browser
        function onFolderFailed(cache) { win.showReference(cache ? "cacheFolder" : "configFolder") }
        function onOwnershipReview(path) { sheet.get().form("trust",{path}) }
        function onProjectChanged() {
            win.treeTarget=""
            win.dismissMenuExcept(menuKey)
            if (!win.publishing) return
            if (win.work.root!==win.publishing) win.publishing=""
            else if (!win.work.writing && win.browser.head!==win.publishHead) {
                win.publishing=""
                win.work.prepare("push",{source:win.browser.headBranch,id:win.browser.head})
            }
        }
        function onActivityChanged() {
            if (!win.treeTarget || win.browser.busy) return
            const id=win.treeTarget
            win.treeTarget=""
            if (!win.browser.error && win.commit.id===id) win.command("tree")
        }
        function onHistoryChanged() { win.dismissMenuExcept(menuKey) }
    }
    Connections {
        target: win.work
        function onCloseReady(ticket,saved) {
            if (ticket!==win.closeTicket || !win.closingSoon) return
            if (!saved) { win.cancelClose(); return }
            if (win.work.writing || preferences.item?.saving) return
            win.closingConfirmed=true
            win.close()
        }
        function onDraftChanged() { if (win.closingSoon && win.work.draft) win.cancelClose() }
        function onSettingsSaved(stale,problem) {
            if (stale || problem) win.cancelClose()
            else Qt.callLater(win.finishClose)
        }
        function onCompleted(action,ok) {
            if (!ok) win.cancelClose()
            else Qt.callLater(win.finishClose)
            // Completion can also come through a shortcut on the same page.
            if (sheet.showing && sheet.item.action===action) sheet.item.close()
            if (!ok || action!=="commit") win.publishing=""
        }
        function onFilesChanged() { win.dismissMenuExcept(menuKey) }
        function onPreviewChanged() { win.dismissMenuExcept(menuKey) }
        function onPrepared(action) {
            if (Commands.direct[action] || ["fetchInto","pushTag","pushRevision"].includes(action)) syncBox.get().present(action,win.work.context)
            else sheet.get().form(action,win.work.context.target)
        }
        function onSectionChanged() { win.dismissMenuExcept(menuKey); if (sheet.showing) sheet.item.close() }
    }
    PopupLoader {
        id: viewer
        sourceComponent: Revision { browser: win.browser; host: win }
    }
    PopupLoader {
        id: syncBox
        sourceComponent: SyncPanel {
            host: win; browser: win.browser; y: bar.y+bar.height+8
        }
    }
    PopupLoader {
        id: sheet
        sourceComponent: ActionSheet {
            browser: win.browser; host: win
            onInvoke: id => win.command(id)
            onLayoutAction: (op,name) => win.layoutAction(op,name)
        }
    }
    onActiveChanged: if (active && work) work.checkUpdates()
    Binding {
        target: win.work; property: "reviewHeld"
        value: win.popup || exporter.showing || (win.history ? dashboard.reviewHeld : working.reviewHeld)
    }
    Binding {
        target: win.work; property: "tallyVisible"
        value: win.opened && win.visible && win.visibility!==Window.Minimized
    }
    readonly property var commit: browser.commit
    minimumWidth: 860; minimumHeight: 540
    title: opened ? browser.tabs[browser.current] + " — Refspec" : "Refspec"
    Component.onCompleted: {
        placement.open(win,rememberWindow ? "workspace" : "",WindowFit.opening(win,1360,840))
    }
    SessionSettings {
        id: layout
        category: "layout"
        property real references: 0.18
        property real inspector: 0.27
        property string hiddenHistory: ""
        property real details: 0.51
        property real local: 0.25
        property real groups: 0.5
        property real compose: 0.27
        property string copies: "{}"
        property string workspaces: "[]"
    }
    property bool closingSoon: false
    property bool closingConfirmed: false
    property int closeTicket: 0
    function cancelClose() {
        ++closeTicket
        closingSoon=false
    }
    function finishClose() {
        if (closingSoon && !work.writing && !preferences.item?.saving)
            work.flushForClose(++closeTicket)
    }
    onClosing: event => {
        if (!closingConfirmed && (work.needsSave() || work.writing || preferences.item?.saving)) {
            event.accepted=false
            if (!closingSoon) {
                closingSoon=true
                finishClose()
            }
            return
        }
        closingSoon=false
        closingConfirmed=false
        if (preferences.active) preferences.item.close()
        if (rememberWindow) {
            layout.references = dashboard.leftRatio
            layout.inspector = dashboard.rightRatio
            layout.hiddenHistory = dashboard.hiddenHistory.join(" ")
            layout.details = dashboard.detailsRatio
            layout.local = working.ratio
            layout.groups = working.groups
            layout.compose = working.compose
            layout.copies = JSON.stringify(layouts)
        }
    }
    PopupLoader {
        id: chooser
        function open() { get().open() }
        sourceComponent: FolderDialog {
            objectName: "repositoryFolder"
            parentWindow: win
            title: "Open repository"
            onAccepted: win.browser.openFolder(selectedFolder)
        }
    }
    PopupLoader {
        id: sets
        sourceComponent: WorkspaceSets {
            browser: win.browser
            storage: layout
        }
    }
    PopupLoader {
        id: collection
        sourceComponent: Controls.Popup {
            id: dialog
            parent: Controls.Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(875,win.width-56); height: Math.min(590,win.height-74)
            modal: true; focus: true; padding: 11
            background: PopupFrame {}
            Controls.Overlay.modal: Rectangle { color: "#93090c10" }
            contentItem: Repositories {
                id: collectionView
                browser: win.browser
                onDismissed: dialog.close()
                onCommand: id=>{ dialog.close(); win.command(id) }
            }
            onOpened: collectionView.begin()
        }
    }
    function directSync(action) {
        if (opened && !popup && !work.writing && !(work.bare && action==="pull"))
            work.prepare(action,{direct:true})
    }
    readonly property bool canSync: opened && !popup && !work.writing && activeFocusItem?.cursorPosition===undefined
    component AppKey: Hotkey { host: win; available: !win.popup; onActivated: win.command(command) }
    component ProjectKey: AppKey { scope: "Repository"; available: win.opened && !win.popup }
    component TransferKey: Hotkey {
        host: win; scope: "Direct transfers"
        sequence: Commands.direct[command]; available: win.canSync
        onActivated: win.directSync(command)
    }
    TransferKey { command: "fetch" }
    TransferKey { command: "pull"; available: win.canSync && !win.work.bare }
    TransferKey { command: "push" }

    AppKey { command: "repositories" }
    AppKey { command: "open" }
    AppKey { command: "palette" }
    AppKey { command: "settings" }
    AppKey { command: "quit"; available: !win.popup }
    AppKey { command: "reopen"; available: !win.popup && !!win.closedPath }
    Hotkey { host: win; label: "Application menu"; sequence: "F10"; available: !win.popup; onActivated: win.applicationMenu() }
    Hotkey { host: win; label: "Next control"; sequence: "F6"; onActivated: win.activeFocusItem?.nextItemInFocusChain().forceActiveFocus() }

    AppKey { command: "terminal" }
    ProjectKey { command: "folder" }
    ProjectKey { command: "refresh" }
    ProjectKey { command: "head"; available: !win.popup && !!win.browser.head }
    ProjectKey { command: "tree"; available: !win.popup && !!win.commit.id && !win.browser.busy }
    ProjectKey { command: "search" }
    ProjectKey { command: "dashboard"; label: "Dashboard"; sequence: "Alt+1" }
    ProjectKey { command: "changes"; label: "Local Changes"; sequence: "Alt+2" }
    ProjectKey { command: "stashes"; label: "Stashes"; sequence: "Alt+3" }
    Hotkey {
        host: win; scope: "Local changes"; label: "Stage all"; sequence: "Ctrl+Shift+S"
        available: win.opened && win.work.section==="changes" && !win.popup && !win.work.writing &&
                   win.work.files.some(f=>!f.staged && !f.conflict)
        onActivated: win.work.run("stageAll")
    }
    component TabKey: Hotkey { host: win; scope: "Tabs"; available: win.opened && !win.popup }
    TabKey { sequence: "Ctrl+W"; label: "Close project"; onActivated: win.closeTab(win.browser.current) }
    TabKey { sequence: Commands.nextTab; label: "Next project"; onActivated: win.browser.activate((win.browser.current+1)%win.browser.tabs.length) }
    TabKey { sequence: Commands.previousTab; label: "Previous project"; onActivated: win.browser.activate((win.browser.current+win.browser.tabs.length-1)%win.browser.tabs.length) }
    component BackKey: Hotkey {
        host: win; scope: "History"; label: "Back to commit"
        available: win.history && win.browser.file>=0 && !win.popup && win.activeFocusItem?.cursorPosition===undefined
        onActivated: dashboard.back()
    }
    BackKey { sequence: "Escape" }
    BackKey { sequence: "Alt+Left" }
    Hotkey {
        host: win; scope: "History"; label: "Find a message or commit ID"; sequence: "Ctrl+F"
        available: win.opened && win.history && !win.comparing && !win.popup
        onActivated: dashboard.find()
    }

    showName: width>980 || !opened
    leadingContent: Key {
        id: menuKey
        objectName: "applicationMenu"
        symbol: "menu"; hint: "Application menu   F10"
        focusPolicy: Qt.TabFocus
        onClicked: win.applicationMenu()
    }
    titleContent: RowLayout {
        anchors.fill: parent; spacing: 6
        Key {
            objectName: "showRepositories"
            visible: win.opened; text: "Repositories"; hint: "Repositories  "+Commands.shortcut("repositories")
            onClicked: win.command("repositories")
        }
        ListView {
            id: projects
            objectName: "projects"
            Layout.preferredHeight: Materials.tabHeight
            Layout.fillWidth: true
            Layout.preferredWidth: win.work.prefs.fixedTabs===false ? contentWidth : count*169
            Layout.maximumWidth: Layout.preferredWidth
            orientation: ListView.Horizontal; clip: true; spacing: 3
            model: win.browser.tabs; currentIndex: win.browser.current
            property string dragging: ""
            property real pointer: 0
            property int destination: -1
            function track(x) {
                pointer=x
                const hit=indexAt(contentX+Math.min(width-1,Math.max(0,x)),height/2)
                if (hit>=0) destination=hit
                else if (x<=0 && atXBeginning) destination=0
                else if (x>=width && atXEnd) destination=count-1
            }
            EdgeScroll {
                view: projects
                horizontal: true
                dragging: !!projects.dragging
                pointer: projects.pointer
                edge: 24
                speed: 600
                onAdvanced: projects.track(projects.pointer)
            }
            function reveal() {
                if (currentIndex>=0) positionViewAtIndex(currentIndex,ListView.Contain)
            }
            onCurrentIndexChanged: Qt.callLater(reveal)
            onWidthChanged: Qt.callLater(reveal)
            delegate: Rectangle {
                id: tab
                required property string modelData
                required property int index
                readonly property int endWidth: 26
                readonly property bool active: index === win.browser.current
                readonly property string title: win.tabTitle(modelData)
                Accessible.role: Accessible.PageTab
                Accessible.name: title
                Accessible.description: modelData
                Accessible.selected: active
                readonly property string recovery: win.work.recoveries[modelData] || ""
                readonly property string issue: win.work.incidents[modelData]?.summary || ""
                readonly property bool running: win.work.writing && win.work.locked(modelData)
                readonly property bool marked: !!(recovery || issue || running)
                objectName: "tab-"+index
                T.ContextMenu.onRequested: p=>{
                    const path=tab.modelData
                    const i=tab.index
                    win.showMenu(tab,p,tab.title,[
                        !tab.active && Actions.item("Switch to tab",()=>win.browser.visitProject(path)),
                        Actions.item("Copy repository path",()=>win.browser.copyText(path)),
                        tab.active && Actions.item("Open folder",()=>win.command("folder")),
                        tab.active && Actions.item("Open terminal",()=>win.command("terminal")),
                        i>0 && Actions.item("Move left",()=>win.browser.moveTab(i,i-1),"",true),
                        i+1<projects.count && Actions.item("Move right",()=>win.browser.moveTab(i,i+1)),
                        !win.work.locked(path) && Actions.item("Close tab",()=>win.closeTab(i),tab.active ? "Ctrl+W" : "",true),
                        projects.count>1 && Actions.item("Close other tabs",()=>{
                            for (let j=projects.count-1;j>=0;--j) if (j!==i) win.closeTab(j)
                        }),
                        i+1<projects.count && Actions.item("Close tabs to the right",()=>{
                            for (let j=projects.count-1;j>i;--j) win.closeTab(j)
                        }),
                        win.closedPath && Actions.item("Reopen closed tab",()=>win.command("reopen"),"Ctrl+Shift+T")
                    ])
                }
                TapHandler { acceptedButtons: Qt.MiddleButton; onTapped: win.closeTab(tab.index) }
                TextMetrics { id: measure; text: tabName.text; font: tabName.font }
                width: win.work.prefs.fixedTabs===false ? Math.min(285,Math.max(113,Math.ceil(measure.advanceWidth)+60)) : 166
                height: projects.height; radius: 3; color: active ? "#131819" : "#393b42"; border.color: "#25262b"
                Rectangle { visible: tab.active; height: 2; x: 3; width: parent.width-6; y: 1; color: win.skin.SystemAccentColor }
                Label {
                    visible: tab.marked || tab.active
                    width: tab.endWidth; height: parent.height
                    text: tab.issue ? "!" : tab.recovery ? "↻" : tab.running ? "…" : "●"
                    font.pixelSize: tab.marked ? 17 : 10; font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    color: tab.issue ? "#ff967c" : tab.marked ? "#ffca76" : win.skin.SystemAccentColor
                }
                Label {
                    id: tabName
                    objectName: "tabTitle-"+tab.index
                    // The lamp and the close key occupy equal permanent bays.
                    x: tab.endWidth; width: tab.width-2*x; height: parent.height
                    horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle
                    text: tab.title
                    font.weight: Font.DemiBold; color: tab.active ? "#f6f4ef" : "#b0b6c1"
                }
                MouseArea {
                    anchors.fill: parent; anchors.rightMargin: tab.endWidth; hoverEnabled: true
                    preventStealing: true
                    property real start
                    onPressed: event=>start=mapToItem(projects,event.x,0).x
                    onPositionChanged: event=>{
                        if (!pressed) return
                        const x=mapToItem(projects,event.x,0).x
                        if (!projects.dragging && Math.abs(x-start)<Qt.styleHints.startDragDistance) return
                        projects.dragging=tab.modelData
                        projects.track(x)
                    }
                    onCanceled: projects.dragging=""
                    onReleased: event=>{
                        const from=projects.dragging
                        projects.dragging=""
                        if (!from) { if (containsMouse) win.browser.activate(tab.index); return }
                        if (event.y>=-8 && event.y<=height+8 && projects.destination>=0)
                            win.browser.moveTab(win.browser.tabs.indexOf(from),projects.destination)
                    }
                    Tip {
                        shown: !projects.dragging && parent.containsMouse
                        text: tabName.truncated ? tab.title : tab.modelData
                        detail: [tabName.truncated ? tab.modelData : "",tab.recovery,tab.issue].filter(Boolean).join(" · ")
                    }
                }
                Rectangle {
                    visible: !!projects.dragging && projects.destination===tab.index
                    width: 3; height: parent.height; color: "#ffbd60"
                    x: win.browser.tabs.indexOf(projects.dragging)<tab.index ? parent.width-width : 0
                }
                Controls.AbstractButton {
                    anchors.right: parent.right; width: tab.endWidth; height: parent.height
                    Accessible.name: "Close " + tab.modelData
                    contentItem: Label { text: "×"; horizontalAlignment: Text.AlignHCenter; color: parent.hovered ? "#fff" : "#9ba3b0"; font.pixelSize: 19 }
                    onClicked: win.closeTab(tab.index)
                }
            }
        }
        Key {
            objectName: "allProjects"
            visible: projects.count>1 && projects.contentWidth>projects.width
            text: "▾  "+projects.count; hint: "All projects"
            onClicked: switcher.get().open()
            PopupLoader {
                id: switcher
                sourceComponent: Controls.Popup {
                    id: choices
                    y: 33; x: -width+54
                    width: Math.min(360,projects.x+projects.width+40)
                    height: paths.implicitHeight+2*padding
                    padding: 11; focus: true; margins: 9
                    background: PopupFrame {}
                    onOpened: paths.begin()
                    contentItem: Picker {
                        id: paths
                        prompt: "Find a project by name or path"; fieldName: "projectSearch"
                        searchable: true; maximumRows: 8; elide: Text.ElideLeft
                        currentValue: win.browser.tabs[win.browser.current] || ""
                        entries: win.browser.tabs.map((path,index)=>({
                            label:win.tabTitle(path), index, value:path,
                            detail:(index===win.browser.current ? "Current · " : "")+path
                        }))
                        onChosen: entry=>{ win.browser.activate(entry.index); choices.close() }
                    }
                }
            }
        }
        Key { objectName: "openTab"; symbol: "plus"; hint: "Open repository  "+Commands.shortcut("open"); onClicked: chooser.open() }
        Item { Layout.fillWidth: true }
        Readout {
            backlight: win.work.writing ? Readout.Amber : Readout.Mint
            Layout.preferredWidth: 170; Layout.preferredHeight: 29
            MouseArea {
                anchors.fill: parent; enabled: !!win.browser.head
                hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: win.command("head")
                Tip { shown: parent.containsMouse; text: "Go to HEAD   "+Commands.shortcut("head"); detail: win.browser.head }
            }
            Rectangle { x: 12; y: 11; width: 7; height: 7; radius: 4; color: win.opened ? parent.ink : "#596262" }
            Label {
                x: 30; height: parent.height; mono: true; font.pixelSize: 12; color: parent.ink
                text: win.opened ? "HEAD   "+(win.browser.head.slice(0,9) || "UNBORN") : "NO PROJECT"
            }
        }
        Row {
            Layout.leftMargin: 4; Layout.rightMargin: 22; spacing: 3
            Repeater { model: 10; Rectangle { width: 3; height: 15; radius: 1; color: "#202126" } }
        }
        Key { objectName: "commandFinder"; symbol: "search"; hint: "Find command   "+Commands.shortcut("palette"); onClicked: win.command("palette") }
    }
    CommandBar {
        id: bar
        x: win.rim; y: win.headerHeight; width: win.width-2*x; height: win.opened ? Materials.toolbarHeight : 0
        visible: win.opened; browser: win.browser; comparing: win.comparing
        onCommand: action=>win.command(action)
    }
    Rectangle {
        anchors { top: bar.bottom; left: bar.left; right: bar.right; bottom: status.top }
        color: "#101214"; radius: 4
        Loader {
            id: welcome
            anchors.centerIn: parent; active: !win.opened
            width: Math.min(960,parent.width-32); height: Math.min(620,parent.height-32)
            sourceComponent: Repositories {
                browser: win.browser
                onCommand: id=>win.command(id)
                Component.onCompleted: begin()
            }
        }
        WorkPage {
            id: working
            anchors.fill: parent; anchors.margins: 3
            work: win.work; browser: win.browser; visible: win.opened && !win.history
            ratio: win.rememberWindow ? layout.local : 0.25
            groups: win.rememberWindow ? layout.groups : 0.50
            compose: win.rememberWindow ? layout.compose : 0.27
            onCommand: action=>win.command(action)
        }
        Dashboard {
            id: dashboard
            hiddenHistory: win.rememberWindow ? layout.hiddenHistory.split(" ").filter(Boolean) : []
            onCommand: action=>win.command(action)
            anchors.fill: parent; anchors.margins: 3; browser: win.browser; visible: win.opened && win.history
            leftRatio: win.rememberWindow ? layout.references : 0.18
            rightRatio: win.rememberWindow ? layout.inspector : 0.27
            detailsRatio: win.rememberWindow ? layout.details : 0.51
        }
    }
    DropArea {
        anchors.fill: parent
        enabled: !win.work.writing
        onDropped: drop => { if (drop.hasUrls) { win.browser.openFolders(drop.urls); drop.acceptProposedAction() } }
    }
    RowLayout {
        id: status
        anchors { bottom: parent.bottom; left: bar.left; right: bar.right; leftMargin: 9; rightMargin: 9; bottomMargin: win.placement.framed ? 6 : 0 }
        height: 29; spacing: 12
        Rectangle { implicitWidth: 7; implicitHeight: 7; radius: 4; color: win.failure ? "#f48b70" : win.pending ? "#ffb652" : "#6ac9aa" }
        Label {
            id: statusLine
            Layout.fillWidth: true; Layout.minimumWidth: 0
            mono: true; font.pixelSize: 12; elide: Text.ElideRight
            HoverHandler { id: statusHover }
            Tip { shown: statusHover.hovered && statusLine.truncated; text: statusLine.text }
            text: (win.closingSoon ? (win.work.writing ? "Closing after the current operation…" : "Saving before close…") : "") || win.failure.split("\n")[0] || (!syncBox.showing && win.work.transfer) || (win.work.stale ? "Repository changed · finish this review to refresh" : "") || win.work.notice || (win.opened ? (win.history ? "History   "+win.browser.scope : win.work.section==="stashes" ? "Stashes" : "Local Changes") : "Repositories")
            color: win.failure ? "#ffbdab" : "#bbc2c9"
            MouseArea {
                anchors.fill: parent
                enabled: !!win.failure || !!win.work.notice
                onClicked: win.command("log")
            }
        }
        Key {
            objectName: "keepOpen"; Layout.preferredHeight: 27
            visible: win.closingSoon; text: "Keep open"
            onClicked: win.cancelClose()
        }
        Key {
            objectName: "dropProblems"; Layout.preferredHeight: 27
            visible: win.browser.dropFailures.length>0
            text: win.browser.dropFailures.length+" failed to open"
            onClicked: win.showMenu(this,Qt.point(0,0),"Could not open",win.browser.dropFailures.map(f=>
                Actions.item(f,()=>win.browser.copyText(f))).concat([Actions.item("Dismiss",()=>win.browser.dismissDropFailures(),"",true)]))
        }
        Key {
            objectName: "recovery"
            visible: !!win.work.operation
            enabled: !win.work.writing && !win.browser.busy
            text: "Resume "+win.work.operation; Layout.preferredHeight: 27; kind: Key.Primary
            onClicked: win.command("changes")
        }
        Key {
            objectName: "stopTransfer"; visible: !!win.work.transfer && !syncBox.showing
            text: "Stop"; Layout.preferredHeight: 27
            enabled: win.work.transfer!=="Stopping…"; onClicked: win.work.stopTransfer()
        }
        Meter {
            objectName: "operationState"
            Layout.preferredWidth: 100; Layout.preferredHeight: 23
            backlight: win.failure ? Readout.Red : win.pending || win.work.stale ? Readout.Amber : Readout.Mint
            text: win.failure ? "ERROR" : win.work.writing ? (win.work.transfer ? "TRANSFER" : "WORKING") :
                  win.pending ? "READING" : win.work.stale ? (win.popup ? "UPDATE HELD" : "CHANGED · F5") : "READY"
        }
        Meter {
            objectName: "selectedRevision"
            Layout.preferredWidth: 162; Layout.preferredHeight: 23
            backlight: Readout.Amber
            text: win.opened && win.commit.id ? "SELECTED   "+win.commit.id.slice(0,10) : ""
        }
        Key {
            id: operations
            objectName: "operations"
            text: "Operations"; Layout.preferredHeight: 27
            hint: "Review operations and errors"
            onClicked: win.command("log")
        }
    }

}

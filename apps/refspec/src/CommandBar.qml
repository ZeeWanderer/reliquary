pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Layouts
import "Commands.js" as Commands

Rectangle {
    id: bar
    required property var browser
    required property bool comparing
    readonly property var work: browser.workspace
    signal command(string action)
    readonly property int branchWidth: Math.round(Math.max(125,Math.min(224,width*0.16)))
    readonly property var hidden: (work.prefs.hidden || "").split(" ")
    readonly property bool endsInActions: visibleCount>0 && commands[visibleCount-1]?.[0]==="actions"
    // Reserve the widest utility gap so hiding a key cannot change the fit calculation.
    function startsGroup(index) {
        return index>0 && index<commands.length && Commands.group(commands[index][0])!==Commands.group(commands[index-1][0])
    }
    readonly property int available: {
        let room=width-18-pages.implicitWidth-branchWidth-utilities.implicitWidth-48
        if (!hidden.includes("branch")) room-=38
        if (comparing) room-=back.implicitWidth+4
        for (let i=0;i<commands.length;i++) {
            room-=32+(startsGroup(i) ? 17 : i>0 ? 3 : 0)
            if (room<0) return i
        }
        return commands.length
    }
    property int visibleCount: 0
    property string overflowFocus: ""
    Component.onCompleted: visibleCount=available
    onAvailableChanged: {
        // Move keyboard focus before hiding a key. Restore it if focus is still on More.
        for (let i=0;i<keys.count;i++) {
            const key=keys.itemAt(i)
            if (i>=available && key?.activeFocus) {
                overflowFocus=key.modelData[0]
                more.forceActiveFocus(Qt.TabFocusReason)
            }
        }
        visibleCount=available
        if (more.activeFocus && overflowFocus) {
            const index=commands.findIndex(e=>e[0]===overflowFocus)
            if (index>=0 && index<visibleCount) keys.itemAt(index)?.forceActiveFocus(Qt.TabFocusReason)
        }
    }
    readonly property var commands: Commands.toolbar(work.prefs.pinned)
        .filter(e=>!hidden.includes(e[0]))
    function menuEntry(entry,group=false) {
        const id=entry[0]
        const option=Actions.item(entry[1],()=>bar.command(id),entry[4] || "",group)
        option.reason=Commands.reason(entry,browser)
        return option
    }
    function menuItems(ids,group=false) {
        return ids.map((id,index)=>menuEntry(Commands.entries.find(e=>e[0]===id),group && index===0))
    }
    function openMenu(key,title,items) {
        return bar.Window.window.showMenu(key,Qt.point(0,key.height+5),title,items)
    }
    property var destinations
    property int lookup: -1
    property string reviewSource: ""
    property string reviewLocal: ""
    function remoteActions(menu,name,source,local) {
        reviewLocal=local
        reviewSource=source
        destinations=menu
        lookup=work.loadDestinations(true,name)
    }
    function openExternally() {
        reviewSource=""; reviewLocal=""
        const entries=menuItems(Commands.projectTools.filter(id=>id!=="editor"))
        destinations=openMenu(tools,"Open externally",entries)
        lookup=work.loadDestinations(browser.remotes.length>0)
    }
    Connections {
        target: bar.work
        function onDestinationsReady(items) {
            const menu=bar.destinations
            if (!menu?.visible || items.ticket!==bar.lookup) return
            bar.destinations=null
            const entries=[]
            const editors=items.editors || []
            if (!bar.work.bare) for (const item of editors) {
                const option=Actions.item("Open in "+item.name,()=>bar.work.launch("editor","",item.program),"",!entries.length)
                option.image=item.image
                option.editor=true
                if (item.missing) option.reason="Unavailable · choose another editor in Settings"
                const name=item.program.split("/").pop()
                const mode=bar.work.prefs.editorMode
                const code=["code","code-insiders","codium","cursor","zed"].includes(name)
                const supported=code || (mode==="New window" && name==="kate")
                option.detail="Repository"+(mode && mode!=="Default" ? (supported ? " · "+mode : " · editor default") : "")
                entries.push(option)
                if (item.missing) continue
                const file=bar.work.section==="changes" ? bar.work.files[bar.work.file]?.name : ""
                const targets=(items.projects || []).filter(p=>p.endsWith(".code-workspace") ? code && name!=="zed" :
                    p.endsWith(".sublime-project") ? name==="subl" : name==="kdevelop")
                if (file) targets.unshift(file)
                for (const target of targets) {
                    const entry=Actions.item(item.name+" · "+target,()=>bar.work.launch("editor",target,item.program))
                    entry.image=item.image
                    entry.editor=true
                    entries.push(entry)
                }
            }
            const host=bar.Window.window
            if (!items.only && !bar.work.bare && !editors.length)
                entries.push(Actions.item("Choose editor…",()=>host.settings(false,"","Tools"),"",true))
            if (items.failure)
                entries.push(Actions.item("Retry reading remotes",()=>bar.openExternally(),"",true))
            const links=items.links || {}
            let first=true
            for (const name of Object.keys(links)) {
                if (items.only && items.only!==name) continue
                const url=links[name]
                const provider=items.comparisons?.[name]
                if (bar.reviewSource && provider) {
                    const source=bar.reviewSource, local=bar.reviewLocal
                    const targets=provider==="source" ? [] : bar.browser.refs
                        .filter(r=>r.kind==="remotes" && r.name.startsWith(name+"/"))
                        .map(r=>r.name.slice(name.length+1)).filter(b=>b!==source)
                    const title=local ? "Create pull request for "+name+"/"+source+"…" : "Create pull request…"
                    if (targets.length || provider!=="pair")
                        entries.push(Actions.item(title,()=>host.propose({remote:name,source,url,targets,local}),"",true))
                }
                const option=Actions.item("Visit "+name+" in browser",()=>bar.work.visitRemote(name,url),"",first)
                option.detail=url.replace(/^https:\/\//,"")
                entries.push(option)
                first=false
            }
            for (const name of Object.keys(items.aliases || {})) {
                if (items.only && items.only!==name) continue
                const option=Actions.item("Set web address for "+name+"…",()=>host.settings(true,name),"",first)
                option.detail=items.aliases[name]
                entries.push(option)
                first=false
            }
            if (entries.length) menu.appendItems(entries)
        }
    }
    function customize() {
        return Actions.item("Customize toolbar…",()=>bar.command("settings"),"",true)
    }
    component CommandKey: Key {
        id: cap
        required property var modelData
        symbol: modelData[2]
        T.ContextMenu.onRequested: p=>bar.Window.window.showMenu(cap,p,"Toolbar",[
            bar.customize(),
            Actions.item("Find command…",()=>bar.command("palette"),Commands.key("palette")),
            Actions.item(Commands.label("shortcuts"),()=>bar.command("shortcuts"),Commands.key("shortcuts"))
        ])
        objectName: "command-"+modelData[0]
        readonly property string reason: Commands.reason(modelData,bar.browser)
        readonly property string shortcut: Commands.direct[modelData[0]] || ""
        hint: (modelData[0]==="branch" ? "Create branch at HEAD" : modelData[1])+
              (shortcut ? " · Run directly with Ctrl+click or "+shortcut : "")+(reason ? " · "+reason : "")
        MouseArea {
            anchors.fill: parent; enabled: !!cap.shortcut
            onPressed: event=>event.accepted=event.modifiers===Qt.ControlModifier
            onClicked: bar.Window.window.directSync(cap.modelData[0])
        }
        lamp: symbol==="pull" ? bar.Window.window?.skin.incoming : symbol==="push" ? bar.Window.window?.skin.outgoing : null
        illuminated: symbol==="pull" ? /↓[1-9]/.test(bar.browser.divergence) :
                     symbol==="push" && /↑[1-9]/.test(bar.browser.divergence)
        hintDetail: illuminated ? (symbol==="pull" ? "Incoming commits" : "Outgoing commits")+" · "+bar.browser.divergence : ""
        kind: modelData[0]==="actions" ? Key.Utility : Key.Command
        blocked: !!reason && !Commands.reason(modelData,bar.browser,false)
        enabled: !reason
        onClicked: bar.command(modelData[0])
    }
    gradient: Gradient {
        GradientStop { position: 0; color: "#64656d" }
        GradientStop { position: 0.04; color: "#55565e" }
        GradientStop { position: 1; color: "#34353b" }
    }
    RowLayout {
        anchors.fill: parent; anchors.leftMargin: 9; anchors.rightMargin: 9; spacing: 0
        Row {
            id: pages
            spacing: 3
            Repeater {
                model: ["dashboard","changes","stashes"]
                Key {
                    id: page
                    required property string modelData
                    readonly property bool counted: modelData!=="dashboard"
                    readonly property int total: !counted ? -1 : modelData==="changes" ? bar.work.changeCount : bar.work.stashCount
                    readonly property bool limited: modelData==="stashes" && total>=500
                    objectName: modelData+"Page"
                    text: ({"dashboard":"Dashboard","changes":"Local Changes","stashes":"Stashes"})[modelData]
                    legendReserve: counted ? 30 : 0
                    hint: !counted || !enabled ? text : text+" · "+(total<0 ? "Count unavailable" :
                          (limited ? "At least " : "")+total)
                    kind: Key.Command
                    lit: bar.work.section===modelData && !bar.comparing
                    enabled: !bar.work.bare || modelData==="dashboard"
                    onClicked: bar.command(modelData)
                    Readout {
                        visible: page.counted
                        x: parent.width-38; y: 8+page.legendOffset
                        width: 32; height: 18
                        illuminated: page.total>0; dimmed: !illuminated
                        Label {
                            objectName: page.modelData+"Tally"
                            anchors.centerIn: parent
                            width: parent.width-4; horizontalAlignment: Text.AlignHCenter
                            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8
                            text: page.total<0 ? "" : page.limited ? "500+" : page.total>999 ? "999+" : String(page.total)
                            color: parent.ink
                            mono: true; font.pixelSize: 11; font.weight: Font.Bold
                        }
                    }
                }
            }
            Key { objectName: "layouts"; symbol: "layout"; hint: "Manage page layouts"; onClicked: bar.command("pages") }
        }
        Key { id: back; Layout.leftMargin: 4; visible: bar.comparing; text: "Back"; hint: "Back to history  Esc"; onClicked: bar.command("dashboard") }
        Item { Layout.fillWidth: true; Layout.minimumWidth: 16 }
        RowLayout {
            spacing: 3
            Repeater {
                id: keys
                model: bar.commands
                CommandKey {
                    id: commandKey
                    required property int index
                    visible: index<bar.visibleCount
                    Layout.preferredWidth: 32
                    readonly property bool boundary: bar.startsGroup(index)
                    Layout.leftMargin: boundary ? 14 : 0
                    KeySeparator { x: -9; visible: commandKey.boundary }
                }
            }
        }
        Row {
            id: utilities
            Layout.leftMargin: bar.endsInActions ? 3 : 16; spacing: 3
            Key {
                id: tools
                objectName: "projectTools"
                symbol: "external"; hint: "Open externally · Editor, terminal, folder or browser"
                onClicked: bar.openExternally()
            }
            Key {
                id: more
                objectName: "repositoryMenu"
                onActiveFocusChanged: if (!activeFocus) bar.overflowFocus=""
                symbol: "more"; hint: "More repository actions"
                onClicked: bar.openMenu(more,"Repository",
                    bar.commands.slice(bar.available).map(e=>bar.menuEntry(e))
                        .concat(bar.menuItems(Commands.repositoryMenu,true),bar.customize()))
            }
        }
        Item { Layout.fillWidth: true; Layout.minimumWidth: 16 }
        CommandKey {
            modelData: Commands.entries.find(e=>e[0]==="branch")
            visible: !bar.hidden.includes("branch")
            Layout.rightMargin: 4
        }
        T.AbstractButton {
            id: branch
            objectName: "branchPicker"
            T.ContextMenu.onRequested: p=>branch.Window.window.showMenu(branch,p,bar.browser.branch,[
                bar.browser.head && Actions.item("Go to HEAD",()=>bar.command("head"),"Ctrl+H"),
                !bar.work.bare && Actions.item("Switch branch…",()=>bar.command("switch")),
                !bar.work.bare && Actions.item("Set upstream…",()=>bar.command("upstream")),
                bar.browser.headBranch && Actions.item("Copy branch name",()=>bar.browser.copyText(bar.browser.headBranch)),
                bar.browser.head && Actions.item("Copy HEAD ID",()=>bar.browser.copyText(bar.browser.head))
            ])
            activeFocusOnTab: !bar.work.bare
            Accessible.name: "Switch branch · "+bar.browser.branch
            onClicked: if (!bar.work.bare) bar.command("switch")
            Tip { shown: branch.hovered || branch.visualFocus; text: (bar.work.bare ? "" : "Switch branch · ")+bar.browser.branch; detail: bar.browser.upstream }
            Layout.preferredWidth: bar.branchWidth; Layout.preferredHeight: 33
            background: Readout {
                id: branchScreen
                backlight: Readout.Amber; illuminated: branch.hovered
                border.color: branch.visualFocus ? "#ffca70" : "#090b0c"
            }
            Label {
                anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 20
                mono: true; font.pixelSize: 13; color: branchScreen.ink; text: bar.browser.branch; elide: Text.ElideMiddle
            }
            Label { visible: !bar.work.bare; anchors.right: parent.right; anchors.rightMargin: 7; height: parent.height; color: branchScreen.ink; text: "▾" }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Controls.Basic as Controls
import "Commands.js" as Commands
import "Actions.js" as Actions

Controls.Popup {
    id: sheet
    required property var browser
    readonly property var work: browser.workspace
    required property var host
    property string action: ""
    property string info: ""
    property string confirm: ""
    property var fields: []
    property var values: ({})
    property var options: []
    property var revisions: []
    function revision(label) { return revisions.find(r=>r.label===label) }
    property var custom: ({})
    readonly property bool useGitMerge: work.prefs.mergeMode==="Git" || !work.prefs.mergeProgram
    FileDialog {
        id: inputFile
        property var destination
        onAccepted: {
            if (sheet.visible && destination?.visible) {
                destination.text=sheet.work.localFile(selectedFile)
                destination.textEdited()
            }
            destination=null
        }
        onRejected: destination=null
    }
    property var bound: ({})
    property string target: ""
    property string origin: ""
    property bool listing: false
    readonly property bool logs: action==="log"
    property string selectedRecord: ""
    onRecordsChanged: if (!records.includes(selectedRecord)) selectedRecord=records[0] || ""
    readonly property var records: logs ? work.log.filter(line=>line.toLowerCase().includes(logFilter.text.toLowerCase())) : []
    property bool caution: false
    signal invoke(string id)
    signal layoutAction(string operation, string name)
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(listing && ["actions","switch"].includes(action) ? 490 : 650,host.width-50)
    height: Math.min(host.height-54,head.height+buttons.height+2*padding+
                     (logs ? 385 : listing ? picker.implicitHeight+8 : Math.max(110,content.implicitHeight+18)))
    modal: true; focus: true; padding: 18
    closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside
    background: PopupFrame { lifted: true }
    Controls.Overlay.modal: Rectangle { color: "#68090d10" }

    property Item invoker
    onAboutToShow: invoker=host.activeFocusItem
    onAboutToHide: if (action==="stats" && confirm==="Stop" && work.busy) work.cancel()
    Connections {
        target: sheet.work
        function onActivityChanged() {
            if (!sheet.work.busy && sheet.action==="stats" && sheet.confirm==="Stop") {
                sheet.confirm="Calculate"
                if (sheet.work.error) sheet.info=sheet.work.error
            }
        }
    }
    onClosed: {
        if (invoker?.visible && invoker.enabled && invoker.Window.window===host)
            invoker.forceActiveFocus()
        else host.focusWorkspace()
        invoker=null
    }
    function set(name, value) { values=Object.assign({},values,{[name]:value}) }
    function form(id,selection=host.commit) {
        action=id
        origin=work.root
        target=selection.id || ""
        listing=false; caution=false; fields=[]; options=[]; values={}; info=""
        scroll.contentY=0
        const ctx=work.context
        const fileCommand=["discard","trash","ignore","resolved"].includes(id)
        const entry=work.files[fileCommand ? Actions.fileIndex(work) : work.file] || {}
        if (fileCommand) set("file",entry.index)
        const stash=work.stashes[work.stash] || {}
        const prefs=work.prefs
        const actions=(prefs.actions || []).map((a,i)=>({a,i})).filter(({a})=>!a.scope || a.scope==="Repository")
        const branch=browser.branch
        const local=browser.refs.filter(r=>r.kind==="heads")
        const remote=browser.refs.filter(r=>r.kind==="remotes")
        const subject=(target.slice(0,12)+"   "+(selection.subject || ""))
        const record=(name,label,value="",kind="text",items=[])=>{
            fields=fields.concat([{name,label,value,kind,items}])
            set(name,value)
        }
        function menu(list) { listing=true; options=list; confirm="" }
        function item(label,verb,detail="",value="") { return {label,verb,detail,value} }
        function commandItems() {
            const entries=Commands.entries.filter(x=>x[0]!=="palette")
            return entries.map(e=>({label:e[1],verb:e[0],detail:Commands.reason(e,browser) || Commands.display(e[4] || ""),disabled:!!Commands.reason(e,browser)}))
        }
        const check=(name,label,on=false)=>record(name,label,on,"check")
        const multiline=(name,label,value="")=>record(name,label,value,"area")
        const pick=(name,label,value,items)=>record(name,label,value,"choice",items)
        confirm=Commands.label(id)
        switch(id) {
        case "lfs": {
            const hasRemotes=browser.remotes.length>0
            const command=(label,verb,detail,available=true)=>({
                label,verb,detail:available ? detail : "Requires a remote",disabled:!available,value:selection
            })
            const list=[
                command("Track pattern or file…","lfsTrack",selection.path || ".gitattributes"),
                command("Fetch objects…","lfsFetch","Cache only",hasRemotes),
                command("Pull content…","lfsPull","Fill working files",hasRemotes),
                command("Push objects…","lfsPush","Keep remote refs",hasRemotes),
                command("Prune local objects…","lfsPrune","Review cache",hasRemotes),
                command("File locks…","lfsList","On server",hasRemotes),
                command("Lock a file…","lfsLock",selection.tracked ? selection.path : "On server",hasRemotes)
            ]
            if (!ctx.enabled) list.unshift(command("Set up for this repository…","lfsSetup",ctx.version))
            menu(list)
            break
        }
        case "lfsTrack":
            record("path","Pattern or repository path",selection.path || "")
            check("literal","Treat as a literal file name",!!selection.path)
            check("lockable","Mark matching files as lockable")
            confirm="Review"; break
        case "lfsFetch": case "lfsPull": case "lfsPush": case "lfsLock": case "lfsList": {
            const remotes=browser.remotes
            const preferred=id==="lfsPush" ? "" : prefs.fetchRemote
            const name=remotes.includes(preferred) ? preferred : remotes.includes("origin") ? "origin" : remotes[0]
            pick("remote","Remote",name,remotes)
            if (id==="lfsLock") record("path","Tracked path",selection.tracked ? selection.path : "")
            if (id==="lfsList") {
                set("path",selection.path || "")
                check("mine","Only my locks · verify with server")
            }
            info=({"lfsFetch":"Preview downloads for HEAD. Leave working files alone.",
                   "lfsPull":"Preview downloads for HEAD and fill working files from the cache.",
                   "lfsPush":"Preview objects for HEAD. Keep remote branches unchanged.",
                   "lfsList":"Read locks and owners from this server."})[id] || ""
            confirm=id==="lfsList" ? "Load locks" : "Review"
            break
        }
        case "lfsLocks":
            if (!ctx.locks.length) {
                info=ctx.address+"\nNo locks on this remote."
                confirm=""
            } else {
                const locks=ctx.locks.slice().sort((a,b)=>Number(b.path===selection.path)-Number(a.path===selection.path))
                const choices=locks.map(lock=>item(lock.path,"lfsUnlock",lock.owner+"  ·  "+lock.remote,
                                                 Object.assign({config:ctx.config},lock)))
                if (selection.mine) choices.unshift(item("Release all my locks…","releaseMine",
                    locks.length+" on "+selection.remote,{remote:selection.remote,config:ctx.config,op:"releaseMine",owned:ctx.locks}))
                menu(choices)
            }
            break
        case "lfsUnlock":
            info=selection.remote+"   ·   "+selection.path+"\nOwner   "+selection.owner+"   ·   "+selection.time
            values=Object.assign({},selection)
            check("force","Force release another owner’s lock")
            confirm="Review"; break
        case "lfsReview":
            info=ctx.text
            caution=selection.op==="prune" || selection.op==="releaseMine" || !!selection.force
            confirm=selection.force ? "Force unlock" : ({track:"Track",prune:"Prune",lock:"Lock",unlock:"Unlock",
                fetch:"Fetch",pull:"Pull",push:"Push",install:"Set up",releaseMine:"Release my locks"})[selection.op]
            break
        case "createPR":
            info=selection.url+"\nSource   "+selection.source+"\nContinue in your browser to review and submit."
            set("remote",selection.remote); set("url",selection.url); set("source",selection.source)
            set("local",selection.local || "")
            if (selection.targets.length)
                pick("base","Target branch",selection.targets.find(b=>b==="main" || b==="master") || selection.targets[0],selection.targets)
            else {
                info+="\nChoose the target branch on the provider page."
                set("base","")
            }
            confirm="Open comparison"; break
        case "trust":
            info=selection.path+"\nGit reports a different owner. Trust this folder only if you trust its configuration and hooks. This adds one safe.directory entry to your global Git configuration."
            set("path",selection.path); confirm="Trust and retry"; caution=true; break
        case "palette":
            menu(commandItems().concat(actions.map(({a,i})=>item(a.label,"runAction","Custom",a.uid)))); break
        case "pages":
            menu(Object.keys(host.layouts).map(n=>item(n,"loadLayout",host.layouts[n].page,n))); break
        case "saveLayout": record("name","Layout name"); break
        case "actions":
            menu(actions.map(({a,i})=>item(a.label,"runAction",a.program,a.uid)))
            break
        case "runAction":
            custom=selection.custom
            bound=Object.assign({branch:browser.branch,id:browser.head || "",file:"",ref:"",remote:"",tag:""},selection)
            delete bound.custom
            info=custom.label+"   ·   "+(prefs.localActions ? "Repository" : "Application")+
                 "\n"+(work.resolvedProgram("",custom.program) || custom.program)+"\n"+origin+
                 (bound.ref ? "\n"+bound.ref : "")+(bound.id ? "  "+bound.id.slice(0,12) : "")+
                 (bound.file || bound.remote ? "\n"+(bound.file || bound.remote) : "")+
                 (custom.wait===false ? "\nStarts independently. Output will not be captured." : "")
            for (const field of custom.inputs || []) {
                const name=field.name, label=field.label || name
                const list=field.type==="Choice" ? (field.options || "").split("|") :
                    field.type==="Local branch" ? local.map(r=>r.name) :
                    field.type==="Remote branch" ? remote.map(r=>r.name) : null
                if (list) pick(name,label,list[0] || "",list)
                else if (field.type==="Checkbox") check(name,label)
                else record(name,label,"",field.type==="Path" ? "path" : "text")
            }
            if (custom.prompt) record("input",custom.prompt)
            if (custom.choices) pick("choice","Choose",custom.choices.split("|")[0],custom.choices.split("|"))
            if (custom.checkbox) check("checked","Enabled")
            if (!bound.remote && custom.args?.includes("{remote}")) record("remote","Remote","origin")
            if (!bound.tag && custom.args?.includes("{tag}")) pick("tag","Tag","",browser.refs.filter(r=>r.kind==="tags").map(r=>r.name))
            confirm="Run"; break
        case "identity":
            info="Local overrides for "+origin+"\nEffective   "+ctx.effectivename+"\n"+ctx.effectiveemail
            record("value","Name",ctx.name || ""); record("extra","Email",ctx.email || "")
            confirm="Save local identity"; break
        case "log":
            logFilter.clear()
            selectedRecord=host.incident.record || work.log[0] || ""
            confirm=""
            break
        case "stats":
            info=ctx.text || "Contributors on HEAD · local dates, inclusive. Leave dates blank for all history."
            record("since","From · YYYY-MM-DD",selection.since || "")
            record("until","Through · YYYY-MM-DD",selection.until || "")
            confirm="Calculate"; break
        case "init": case "clone":
            if (id==="clone") record("url","Git URL or local path")
            record("path","Absolute path to an empty or new directory",id==="clone" && prefs.cloneDir ? prefs.cloneDir+"/" : "")
            record("branch",id==="clone" ? "Branch · optional" : "Initial branch",id==="init" ? "master" : "")
            record("group","Repository group · optional")
            if (id==="clone") {
                record("depth","Depth · 0 for complete history","0")
                check("initialize","Initialize submodules recursively after opening")
            }
            info=id==="clone" ? "Git uses the supplied URL and system credentials. Submodule initialization runs separately after cloning." : "Open an existing repository with "+Commands.shortcut("open")+"."
            confirm=id==="clone" ? "Clone" : "Create"; break
        case "switch":
            if (selection.branch) {
                info="Switch from "+branch+" to "+selection.branch+" at "+target.slice(0,10)
                info+="\n"+ctx.text
                if (ctx.dirty) pick("changes","Local changes","Preserve",["Preserve","Stash and reapply","Leave stashed"])
                set("value",selection.branch); set("extra",target); confirm="Switch"; break
            }
            menu(local.map(r=>({label:r.name,verb:"checkout",value:r,detail:r.name===branch ? "Current" : r.id.slice(0,10),disabled:r.name===branch})))
            break
        case "search":
            pick("mode","Find by","message",["message","author","path","id","content"])
            record("query","Text, repository-relative path or object ID")
            pick("scope","Look in","Current results",["Current results","HEAD","All refs"])
            info="Content finds commits that change the occurrence count of a literal string."
            confirm="Search"; break
        case "compare": {
            revisions=browser.refs.map(r=>({id:r.id,ref:r.kind+"/"+r.name,
                label:r.kind+"/"+r.name+"   "+r.id.slice(0,10)})).concat(browser.comparisonChoices().map(c=>({
                id:c.id,label:c.id.slice(0,12)+"   "+c.subject})))
            const labels=revisions.map(r=>r.label)
            const choose=(ref,id)=>revisions.find(r=>r.ref===ref && r.id===id) || revisions.find(r=>r.id===id)
            const to=choose(selection.ref,selection.id) || revisions[0]
            const base=choose(selection.base?.ref,selection.base?.id || browser.comparisonBase) || revisions.find(r=>r.id!==to?.id)
            pick("from","Base",base?.label || "",labels)
            pick("to","Target",to?.label || "",labels)
            info="Review changes from base to target. Each endpoint stays at the displayed commit."+
                 (browser.refs.some(r=>r.kind==="tags") ? "\nTags pointing to trees or blobs cannot be compared as commits." : "")
            confirm="Compare"; break
        }
        case "mergeTarget":
            menu(browser.refs.filter(r=>r.id!==browser.head)
                 .map(r=>item(r.name,"mergeRef",r.kind+"  "+r.id.slice(0,10),r)))
            break
        case "branch": case "tag":
            info=target ? "Start at "+subject : "Start at HEAD"
            record("value",id==="branch" ? "New branch" : "New tag",selection.suggest || "")
            if (selection.tracking) info+="\nTrack "+selection.tracking
            if (id==="branch") check("switchAfter","Switch after creation",true)
            else {
                pick("type","Tag type","Lightweight",["Lightweight","Annotated","Signed"])
                multiline("message","Tag message","")
            }
            confirm=id==="branch" ? "Create branch" : "Create tag"; break
        case "worktree":
            info=ctx.text+"\nBase for a detached checkout or new branch   "+subject
            pick("mode","Checkout",selection.tracking ? "New branch" : ctx.available[selection.existing] ? "Existing branch" : "Detached",
                 Object.keys(ctx.available).length ? ["Detached","New branch","Existing branch"] : ["Detached","New branch"])
            record("branch","New branch",selection.suggest || "")
            pick("existing","Available branch",ctx.available[selection.existing] ? selection.existing : Object.keys(ctx.available)[0] || "",Object.keys(ctx.available))
            record("value","New absolute path"); confirm="Add worktree"; break
        case "stash":
            record("value","Stash message"); check("option","Include untracked files")
            check("keep","Keep staged edits in the index and working tree")
            info="Save changes on "+branch+". Untracked files are included only when selected."; confirm="Save stash"; break
        case "stashPaths": {
            const paths=selection.paths
            set("paths",paths.map(t=>t.index)); set("arguments",paths.map(t=>t.name))
            info=paths.map(t=>t.name).join("\n")+"\nSave staged and unstaged edits for these paths, including selected untracked files."
            record("value","Stash message"); check("option","Leave staged edits in place")
            confirm="Save stash"; break
        }
        case "hiddenPaths":
            if (ctx.paths.length) menu(ctx.paths.map(path=>item(path,"showFile","Resume tracking",path)))
            else { info="No tracked files are marked assume-unchanged.";confirm="Close" }
            break
        case "hideFile": case "showFile":
            info=ctx.text; caution=id==="hideFile"; confirm=id==="hideFile" ? "Assume unchanged" : "Restore flag"; break
        case "cleanup": info=ctx.text; confirm="Run maintenance"; break
        case "moduleAdd":
            info=ctx.text
            record("value","Repository URL"); record("extra","Relative destination")
            record("message","Branch (optional)"); confirm="Add"; break
        case "moduleURL":
            info=ctx.text+"\nEdit .gitmodules only. Use Sync local URL separately."
            record("value","Shared URL",ctx.url); confirm="Edit .gitmodules"; break
        case "moduleLocalURL":
            info=ctx.text+"\nReplace local overrides without fetching."
            confirm="Sync local URL"; caution=true; break
        case "moduleBranch":
            info=ctx.text
            record("value","Branch (blank resets)",ctx.branch || ""); confirm="Update"; break
        case "moduleMove":
            info=ctx.text+"\nMove this checkout and stage the new path."
            record("value","Relative destination"); confirm="Move"; break
        case "moduleSync":
            info="Update these checkouts to the recorded revisions? This may download objects.\n\n"+ctx.text
            check("option","Include nested submodules",!!prefs.nestedModules); confirm="Update"; break
        case "moduleUpdate":
            info=ctx.text+"\nInitialize if needed and check out the recorded revision. This may download objects."
            check("option","Include nested submodules",!!prefs.nestedModules); confirm="Update"; break
        case "moduleDelete": case "moduleDeinit":
            info=ctx.text+(id==="moduleDelete" ? "\nRemove the checkout and stage removal of the link and its configuration." :
                "\nRemove this local checkout. Keep the tracked link and shared configuration.")
            caution=true; confirm=id==="moduleDelete" ? "Remove" : "Deinitialize"; break
        case "stashFileApply": info=ctx.text; confirm="Apply"; break
        case "clearStash":
            info="Remove all "+work.stashes.length+" saved stashes, including their untracked files.\n"+
                  work.stashes.map(s=>s.id.slice(0,10)+"   "+s.title).join("\n")
            set("arguments",work.stashes.map(s=>s.id)); confirm="Clear all"; caution=true; break
        case "fromStash":
            info=stash.title+"\nCreate a branch at the stash base, apply the stash and drop it on success."
            set("extra",stash.id); record("value","New branch name"); confirm="Create branch"; break
        case "apply": case "pop": case "drop":
            set("extra",stash.id)
            info=(stash.title || "")+"\n"+(stash.id || "").slice(0,12)+"   →   "+branch+"\n"+
                (id==="apply" ? "The stash stays in the list." : id==="pop" ? "Remove the stash after a successful apply." : "Remove this saved entry without applying it.")
            if (id!=="drop") check("option","Restore staged state from the stash")
            caution=id!=="apply"; break
        case "patch":
            record("file","Patch file","","path")
            pick("destination","Apply to","Working tree",["Working tree","Index","Index and working tree"])
            pick("whitespace","Whitespace","Git default",["Git default","Fix","Reject"])
            check("threeWay","Three-way merge · requires clean index and working tree")
            confirm="Check patch"; break
        case "patchReview": info=ctx.text; confirm="Apply patch"; caution=true; break
        case "ignore":
            set("path",entry.name)
            info=entry.path
            pick("type","Ignore","Exact path",entry.name?.includes("/") ? ["Exact path","Directory","Pattern"] : ["Exact path","Pattern"])
            record("pattern","Pattern")
            check("local","Only here · info/exclude instead of .gitignore")
            confirm="Preview"; break
        case "ignoreReview": info=ctx.text; confirm="Add rule"; break
        case "upstream": pick("value","Track remote branch",ctx.upstream || "",remote.map(r=>r.name)); break
        case "rename": info=ctx.text; record("value","New branch name",selection.branch); confirm="Rename"; break
        case "branchDescription": info=ctx.text; multiline("value","Description",ctx.initial || ""); confirm="Save"; break
        case "setTracking":
            info=ctx.text
            pick("value","Upstream",ctx.upstream || "",ctx.options || [])
            if (ctx.upstream) check("option","Stop tracking this upstream")
            confirm="Update"; break
        case "remoteEdit":
            info=ctx.text+"\nGit renames matching tracking refs and branch settings."
            record("name","Remote name",selection.remote)
            multiline("value","Fetch addresses · one per line, first used by Fetch",ctx.url || "")
            multiline("push","Push addresses · leave blank to follow fetch",ctx.pushurl || "")
            confirm="Update remote"; break
        case "pushURL":
            info=ctx.text
            multiline("value","Push addresses · leave blank to follow fetch",ctx.pushurl || "")
            confirm="Update"; break
        case "restoreFile": info=(selection.parent ? "Parent "+selection.parent+"   ·   " : "")+ctx.text; caution=true; confirm="Restore"; break
        case "containing":
            info=ctx.text
            if (ctx.refs.length) menu(ctx.refs.map(ref=>item(ref,"copyRef","Copy name",ref)))
            else { info+="   No containing branches or tags"; confirm="Close" }
            break
        case "lockWorktree": info=ctx.text; record("value","Lock reason (optional)"); confirm="Lock"; break
        case "workRemove": info=ctx.text+"\nRemove this directory and its registration. The branch stays."; caution=true; confirm="Remove"; break
        case "resetOther":
            info=ctx.text+"\nOnly the branch tip moves. Your index and files stay in place."
            if (ctx.tip) { caution=true; confirm="Reset branch" }
            else {
                revisions=browser.refs.filter(r=>r.id!==selection.id).map(r=>({id:r.id,
                    ref:"refs/"+r.kind+"/"+r.name,label:r.kind+"/"+r.name+"   "+r.id.slice(0,10)}))
                    .concat(browser.comparisonChoices().filter(c=>c.id!==selection.id).map(c=>({id:c.id,label:c.id.slice(0,12)+"   "+c.subject})))
                pick("tip","New tip",revisions[0]?.label || "",revisions.map(r=>r.label))
                confirm="Review…"
            }
            break
        case "branchDelete": info=ctx.text+"\nGit will reject an unmerged branch."; caution=true; confirm="Delete"; break
        case "unlockWorktree": case "workPrune": case "remoteDelete": case "remotePrune": case "deleteTag": case "deleteRemoteBranch":
            info=ctx.text; caution=true; break
        case "finishFlow":
            info=ctx.text
            check("rebase","Rebase before merging")
            check("squash","Squash commits")
            check("keep","Keep the branch after finishing",true)
            caution=true; confirm="Finish "+ctx.kind; break
        case "fastForward": info=ctx.text; confirm="Fast-forward"; break
        case "remote":
            info="Use a Git URL or local path. SSH identities and credentials come from Git and the system."
            record("value","Remote name",browser.remotes.includes("origin")?"":"origin")
            record("extra","Fetch URL"); record("push","Push URL · optional")
            check("option","Fetch after saving"); confirm="Add remote"; break
        case "commitOptions":
            info="Commit on "+branch+"\n"+(ctx.staged || "Nothing staged")
            check("option","Allow an empty commit")
            pick("extra","Signing","Git default",["Git default","Sign","Do not sign"])
            multiline("message","Commit message",work.draft)
            confirm="Commit"; break
        case "amend":
            info="Replace HEAD "+browser.head.slice(0,12)+"   ·   "+ctx.author+"\n"+(ctx.staged || "No staged changes")+
                 (ctx.published ? "\nA remote branch contains this commit. Amending rewrites published history." : "")
            pick("extra","Signing","Git default",["Git default","Sign","Do not sign"])
            multiline("message","Commit message",work.draft || ctx.subject || ""); caution=true; confirm="Amend"; break
        case "interactive":
            info=ctx.text+"\nReorder lines or change pick to edit, drop, fixup or squash. Keep every ID."
            multiline("message","Replay order · oldest first",ctx.plan); caution=true; confirm="Start replay"; break
        case "reword":
            info=ctx.text; multiline("message","Commit message",ctx.message); caution=true; confirm="Rewrite"; break
        case "dropCommit":
            info=subject+"\n"+ctx.text; caution=true; confirm="Drop commit"; break
        case "reset":
            info=branch+"   →   "+subject+"\nSoft moves HEAD. Mixed also resets the index and keeps files. Hard replaces tracked files after a second review."
            pick("extra","Mode","soft",["soft","mixed","hard"]); caution=true; break
        case "hardReset":
            info=ctx.text
            check("confirmLoss","Discard the listed edits and staged changes")
            caution=true; confirm="Reset and discard"; break
        case "cherry-pick": case "revert":
            info=(id==="revert" ? "Undo newest first" : "Apply oldest first")+" on "+branch+
                 ". Reorder whole lines to change the sequence. Keep each commit once."
            if (ctx.mainlines) pick("mainline","Mainline parent for merges","",Array.from({length:ctx.mainlines},(_,i)=>String(i+1)))
            multiline("order","Commit order",ctx.order || target)
            caution=true; break
        case "merge": case "rebase": case "detach":
            info=branch+"   ←   "+subject+"\n"+origin+"\n"+(ctx.text || "")
            if (id==="merge") {
                if (selection.fastForward) {
                    info+="\nFast-forward only"
                    set("policy","Fast-forward only"); confirm="Fast-forward"; break
                }
                if (ctx.order) {
                    info+="\n"+ctx.order
                    set("policy","Merge commit")
                } else pick("policy","Strategy","Allow fast-forward",["Allow fast-forward","Fast-forward only","Merge commit","Squash"])
                check("pause","Stop before creating a merge commit")
                multiline("message","Merge message · optional","")
            } else if (ctx.dirty) pick("changes","Local changes","Preserve",["Preserve","Stash and reapply","Leave stashed"])
            caution=true; break
        case "abort": case "continue": case "skip":
            info=work.operation+"   ·   "+branch+"\n"+(id==="abort" ? "Abort this operation and abandon its resolution edits." :
                 id==="skip" ? "Omit the current patch from this operation." : "Continue with the staged resolution."); caution=id!=="continue"; break
        case "ours": case "theirs":
            set("value",id)
            set("option",!work.conflict[id+"Present"])
            const side=work.operation==="rebase" ? (id==="ours" ? "Onto" : "Replayed") :
                       (id==="ours" ? "Current" : "Incoming")
            info=entry.path+"\n"+(work.operation || "Conflict")+" · "+side+" · "+
                 (values.option ? "Deleted" : "blob "+work.conflict[id+"Id"].slice(0,12))+"\n"+(values.option ? "Delete the working file to match this side." :
                 "Replace the working file with this revision.")+" Mark it resolved separately."
            caution=true
            confirm=values.option ? "Delete file" : "Replace file"; break
        case "trash":
            set("value",entry.name); info=entry.path+"\nMove this untracked file to Trash. Git has no copy of it."
            caution=true; confirm="Move to Trash"; break
        case "discard": case "resolved": case "mergetool":
            set("expectedPath",entry.path); set("expectedHead",browser.head)
            info=entry.path+"\n"+(id==="discard" ? "Replace the working file with its index version. This cannot be undone." :
                 id==="resolved" ? "Stage the current working version as the resolution." :
                 !useGitMerge ? prefs.mergeProgram+"\\n"+(prefs.mergeArgs || "{local} {base} {remote} {merged}")+
                    "\\nReplace the working file on success, then review before staging." : "Run the configured Git merge tool for this path.")
            caution=id==="discard"; break
        case "submodules": info="Initialize and update this project’s submodules recursively. This can fetch repositories."; break
        }
        open()
        Qt.callLater(()=>{
            if (!sheet.visible) return
            if (sheet.logs) logFilter.forceActiveFocus()
            else if (!sheet.listing) sheet.forceActiveFocus()
            else if (create.visible && !sheet.options.some(entry=>!entry.disabled)) create.forceActiveFocus(Qt.TabFocusReason)
            else picker.begin()
        })
    }
    function choose(item) {
        if (!item || item.disabled) return
        close()
        if (action==="palette" && item.verb==="merge") { form("mergeTarget"); return }
        switch(item.verb) {
        case "releaseMine": work.prepare("lfsReview",item.value); break
        case "lfsPrune": case "lfsSetup":
            work.prepare("lfsReview",{op:item.verb==="lfsPrune" ? "prune" : "install"}); break
        case "lfsTrack": case "lfsFetch": case "lfsPull": case "lfsPush": case "lfsList": case "lfsLock": case "lfsUnlock":
            form(item.verb,item.value); break
        case "showFile": work.prepare("showFile",{path:item.value}); break
        case "copyRef": browser.copyText(item.value); break
        case "checkout": work.prepare("switch",{branch:item.value.name,id:item.value.id}); break
        case "mergeRef": work.prepare("merge",{id:item.value.id,subject:item.value.name}); break
        case "loadLayout": case "resetLayout": case "resetPages": case "undoLayout": layoutAction(item.verb,item.value); break
        case "runAction": {
            const definition=work.prefs.actions?.find(a=>a.uid===item.value)
            if (!definition || work.root!==origin) return
            const selection={custom:definition,id:host.commit.id || browser.head || ""}
            if (definition.args?.includes("{file}") && work.section==="changes")
                selection.file=work.files[Actions.fileIndex(work)]?.name || ""
            work.prepare("runAction",selection)
            break
        }
        default: invoke(item.verb)
        }
    }
    function expanded() {
        const args=custom.args ? custom.args.split("\n") : []
        const variables=Object.assign({},bound,values,{repo:origin})
        return args.map(arg=>Commands.expand(arg,variables))
    }
    function accept() {
        if (work.root!==origin || work.writing) { close(); return }
        const v=Object.assign({},values)
        switch(action) {
        case "lfsList": work.prepare("lfsLocks",v); break
        case "lfsTrack": case "lfsFetch": case "lfsPull": case "lfsPush": case "lfsLock": case "lfsUnlock":
            work.prepare("lfsReview",Object.assign(v,{op:action.slice(3).toLowerCase()})); break
        case "stats":
            if (work.busy) { work.cancel(); confirm="Calculate" }
            else { work.prepare("stats",Object.assign({scan:true},v)); confirm="Stop" }
            return
        case "ignore": case "patch": work.prepare(action+"Review",v); break
        case "stash": work.run("stash",{value:v.value,option:v.option,extra:v.keep?"keep":""}); break
        case "amend": work.run("amend",Object.assign({reviewed:true},v)); break
        case "commitOptions":
            v.reviewed=true
            work.draft=v.message
            work.run("commit",v)
            break
        case "createPR": work.visitRemote(v.remote,v.url,v.source,v.base,v.local); break
        case "trust": browser.trust(v.path); break
        case "containing": case "hiddenPaths": break
        case "search": browser.search(v.mode,v.query,v.scope); break
        case "compare": browser.compareRefs(revision(v.from),revision(v.to)); break
        case "saveLayout": layoutAction(action,v.name); break
        case "init": case "clone": work.startProject(v.path,v.url || "",v.branch,Number(v.depth) || 0,v.group || "",!!v.initialize); break
        case "identity": v.message=work.context.name+"\n"+work.context.email; work.run(action,v); break
        case "runAction":
            work.run("custom",{uid:custom.uid,value:custom.program,arguments:expanded(),option:custom.wait===false})
            break
        case "mergetool": work.run(action,{value:work.prefs.mergetool || "",extra:useGitMerge ? "" : work.prefs.mergeProgram,
                                         message:work.prefs.mergeArgs || "{local} {base} {remote} {merged}"}); break
        case "resolved": work.run("stage",Object.assign(v,{option:true})); break
        case "ours": case "theirs": work.run("chooseSide",v); break
        case "branch": case "tag": case "worktree": v.extra=target; work.run(action,v); break
        case "resetOther": {
            if (work.context.tip) work.run(action,v)
            else {
                const tip=revision(v.tip)
                if (tip) work.prepare(action,Object.assign({},work.context.target,{tip:tip.id,tipRef:tip.ref || ""}))
            }
            break
        }
        case "reset":
            if (v.extra==="hard") work.prepare("hardReset",{id:target})
            else { v.value=target; work.run(action,v) }
            break
        case "rebase": case "detach": case "merge": case "cherry-pick": case "revert":
            v.value=target; work.run(action,v); break
        default: work.run(action,v)
        }
        close()
    }
    readonly property bool valid: {
        if (action==="lfsTrack" || action==="lfsLock") return !!values.path?.trim()
        if (action==="worktree") return !!values.value?.trim() && (values.mode!=="New branch" || !!values.branch?.trim())
        if (action==="hardReset") return !!values.confirmLoss
        if (action==="resetOther") return !!work.context.tip || !!revision(values.tip)
        if (action==="branch") return !!values.value?.trim()
        if (action==="tag") return !!values.value?.trim() && (values.type==="Lightweight" || !!values.message?.trim())
        if (action==="remote") return !!values.value?.trim() && !!values.extra?.trim()
        if (["cherry-pick","revert"].includes(action)) return !!values.order?.trim() && (!work.context.mainlines || !!values.mainline)
        if (action==="patch") return !!values.file && (!values.threeWay || values.destination==="Index and working tree")
        if (action==="ignore") return values.type!=="Pattern" || !!values.pattern?.trim()
        if (action==="commitOptions" && (!values.message?.trim() || (!work.context.staged && !values.option))) return false
        if (action==="search" && (!values.query || !["message","author","path","id","content"].includes(values.mode))) return false
        if (action==="compare") {
            const a=revision(values.from),b=revision(values.to)
            return !!a && !!b && a.id!==b.id
        }
        if (action==="clone" && !values.url) return false
        if (["rename","remoteEdit","fromStash","moduleAdd","moduleURL","moduleMove"].includes(action) && !values.value?.trim()) return false
        if (action==="moduleAdd" && !values.extra?.trim()) return false
        if (action==="rename" && values.value===work.context.target?.branch) return false
        if (action==="setTracking" && !values.option && !work.context.options?.includes(values.value)) return false
        if (action==="runAction") {
            if (!custom?.uid || Commands.inputProblem(custom) || work.root!==origin) return false
            if (custom.args?.includes("{file}") && !bound.file) return false
            if (fields.some(f=>f.kind==="choice" ? !f.items.includes(values[f.name]) :
                   f.kind!=="check" && !String(values[f.name] || "").trim())) return false
        }
        return true
    }
    contentItem: Item {
        Item {
            id: head
            objectName: "sheet-"+sheet.action
            width: parent.width; height: 38
            Legend {
                text: Commands.label(sheet.action)
                warning: sheet.caution
            }
            Rectangle { width: parent.width; y: 31; height: 1; color: "#0d1014" }
            Rectangle { width: parent.width; y: 32; height: 1; color: "#40464d" }
        }
        Picker {
            id: picker
            visible: sheet.listing
            anchors { top: head.bottom; left: parent.left; right: parent.right; bottom: buttons.top; bottomMargin: 8 }
            fieldName: "commandSearch"
            entries: sheet.options
            searchable: ["palette","mergeTarget","switch"].includes(sheet.action) || entries.length>6
            prompt: ({"mergeTarget":"Find a branch or tag","actions":"Find an action","switch":"Find a local branch","compare":"Find a commit",
                      "pages":"Find a layout"})[sheet.action] || "Find a command"
            emptyText: ({"actions":"No custom actions yet","switch":"No local branches","pages":"No saved layouts",
                         "compare":"No other commits loaded"})[sheet.action] || "No entries"
            onChosen: entry=>sheet.choose(entry)
        }
        ColumnLayout {
            anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: buttons.top }
            visible: sheet.logs
            Label {
                visible: !!text; Layout.fillWidth: true; text: sheet.host.failure
                color: "#ffba98"; wrapMode: Text.Wrap; maximumLineCount: 3
            }
            Field {
                id: logFilter
                objectName: "findOperation"; Layout.fillWidth: true; placeholderText: "Filter operations and output"
            }
            Rectangle {
                color: "#101516"; border.color: "#070b0c"; radius: 4
                Layout.fillWidth: true; Layout.fillHeight: true
                ListView {
                    id: logList
                    anchors.fill: parent; anchors.margins: 2; clip: true
                    model: sheet.records
                    keyNavigationEnabled: false
                    delegate: Controls.AbstractButton {
                        id: logRow
                        required property string modelData
                        required property int index
                        width: logRail.rowWidth; height: 31
                        objectName: "operation-"+index
                        background: Rectangle { color: sheet.selectedRecord===logRow.modelData ? "#483921" : logRow.hovered ? "#31373c" : "#151a1d" }
                        contentItem: Label { text: logRow.modelData.split("\n")[0]; leftPadding: 7; mono: true; font.pixelSize: 12 }
                        onClicked: sheet.selectedRecord=modelData
                    }
                }
                Rail { id: logRail; view: logList }
                Label { anchors.centerIn: parent; visible: !logList.count; text: logFilter.text ? "No matching operations" : "No completed operations" }
            }
            Editor {
                objectName: "operationDetail"; readOnly: true; mono: true; text: sheet.selectedRecord
                Layout.fillWidth: true; Layout.preferredHeight: 110
            }
        }
        Flickable {
            id: scroll
            visible: !sheet.listing && !sheet.logs
            anchors { top: head.bottom; left: parent.left; right: parent.right; bottom: buttons.top }
            contentHeight: content.implicitHeight; boundsBehavior: Flickable.StopAtBounds; clip: true
            onContentHeightChanged: if (!sheet.visible) contentY=0
            Column {
                id: content
                width: parent.width-formRail.trackWidth-4; spacing: 10
                Label {
                    visible: !!sheet.info
                    width: parent.width; text: sheet.info+(sheet.action==="clone" && sheet.values.url ?
                        "\nTransport   "+(/^(ssh:|[^/\s]+@[^:]+:)/i.test(sheet.values.url) ? "SSH · system configuration" :
                        /^https?:/i.test(sheet.values.url) ? "HTTP · Git credential helper" :
                        /^git:/.test(sheet.values.url) ? "Git protocol" : "Local or configured Git transport") : ""); wrapMode: Text.Wrap; elide: Text.ElideNone
                    color: sheet.caution ? "#ffb292" : "#d0d8df"; lineHeight: 1.2
                }
                Repeater {
                    model: sheet.fields
                    delegate: Column {
                        id: field
                        required property var modelData
                        visible: {
                            if (sheet.action==="ignore" && modelData.name==="pattern") return sheet.values.type==="Pattern"
                            if (sheet.action==="worktree" && modelData.name==="branch") return sheet.values.mode==="New branch"
                            if (sheet.action==="worktree" && modelData.name==="existing") return sheet.values.mode==="Existing branch"
                            if (sheet.action==="tag" && modelData.name==="message") return sheet.values.type!=="Lightweight"
                            if (sheet.action==="merge" && modelData.name!=="policy")
                                return !["Squash","Fast-forward only"].includes(sheet.values.policy)
                            return true
                        }
                        height: visible ? implicitHeight : 0
                        width: content.width; spacing: 4
                        Label { width: parent.width; text: field.modelData.label; font.bold: true; visible: field.modelData.kind!=="check" }
                        RowLayout {
                            visible: ["text","path","choice"].includes(field.modelData.kind)
                            width: parent.width
                            Field {
                                Layout.fillWidth: true; Layout.preferredHeight: 33; search: false
                                objectName: "input-"+field.modelData.name
                                Component.onCompleted: text=String(field.modelData.value || "")
                                onTextEdited: sheet.set(field.modelData.name,text)
                                id: input
                            }
                            Key {
                                objectName: "browse-"+field.modelData.name; visible: field.modelData.kind==="path"; symbol: "more"; hint: "Choose file…"
                                onClicked: { inputFile.destination=input; inputFile.open() }
                            }
                            ChoiceKey {
                                objectName: "choice-"+field.modelData.name
                                visible: field.modelData.kind==="choice" && options.length>0
                                value: input.text
                                options: field.modelData.items
                                menuWidth: Math.min(390,field.width)
                                hint: "Choose "+field.modelData.label
                                onChosen: value=>{ input.text=value; sheet.set(field.modelData.name,value) }
                            }
                        }
                        Editor {
                            objectName: "area-"+field.modelData.name
                            visible: field.modelData.kind==="area"; width: parent.width; height: 105
                            Component.onCompleted: text=String(field.modelData.value || "")
                            onTextChanged: if (editor.activeFocus) sheet.set(field.modelData.name,text)
                        }
                        Rocker {
                            objectName: "toggle-"+field.modelData.name
                            visible: field.modelData.kind==="check"; checked: !!sheet.values[field.modelData.name]
                            width: Math.min(implicitWidth,parent.width)
                            text: field.modelData.label
                            caution: sheet.caution || field.modelData.name==="force"
                            onToggled: sheet.set(field.modelData.name,checked)
                        }
                    }
                }
                Label {
                    objectName: "actionPreview"; visible: sheet.action==="runAction"; text: visible ? sheet.expanded().map((a,i)=>(i+1)+"   "+JSON.stringify(a)).join("\n") : ""
                    width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; mono: true; font.pixelSize: 12
                }
            }
        }
        Rail { id: formRail; view: scroll; visible: scroll.visible }
        RowLayout {
            id: buttons
            anchors.bottom: parent.bottom; width: parent.width; height: 46
            Key {
                objectName: "copyOperation"; visible: sheet.logs; enabled: !!sheet.selectedRecord; text: "Copy"
                onClicked: sheet.browser.copyText(sheet.selectedRecord)
            }
            Key {
                objectName: "removeOperation"; visible: sheet.logs; enabled: !!sheet.selectedRecord; text: "Remove entry"
                onClicked: {
                    sheet.work.forgetOperation(sheet.work.log.indexOf(sheet.selectedRecord),sheet.selectedRecord)
                    sheet.selectedRecord=sheet.records[0] || ""
                }
            }
            Key {
                objectName: "dismissIncident"
                visible: sheet.logs && (!!sheet.host.incident.record || !!sheet.work.error || !!sheet.work.notice)
                text: "Dismiss notice"
                onClicked: sheet.work.clearNotice()
            }
            Key {
                objectName: "recoverIncident"
                visible: sheet.logs && !!sheet.host.incident.record && sheet.host.incident.record===sheet.selectedRecord
                text: sheet.work.operation ? "Resolve" : sheet.host.incident.remote ? "Review fetch…" :
                      sheet.host.incident.action==="submodules" ? "Review initialization…" : ["fetch","pull","push"].includes(sheet.host.incident.action) ? "Review…" : "Refresh"
                enabled: !sheet.work.writing
                onClicked: {
                    const id=sheet.host.incident.action
                    sheet.close()
                    if (sheet.host.incident.remote && !sheet.work.operation) {
                        sheet.work.prepare("fetch",{remote:sheet.host.incident.remote})
                        return
                    }
                    sheet.host.command(sheet.work.operation ? "changes" : ["fetch","pull","push","submodules"].includes(id) ? id : "refresh")
                }
            }
            Key {
                id: create
                objectName: "createEntry"
                visible: sheet.listing && ["actions","switch","pages"].includes(sheet.action)
                symbol: "plus"; text: sheet.action==="actions" ? "New custom action" : sheet.action==="pages" ? "Save layout" : "Create branch"
                onClicked: sheet.choose({verb:sheet.action==="actions" ? "newAction" : sheet.action==="pages" ? "saveLayout" : "branch"})
            }
            Row {
                visible: sheet.action==="pages"; spacing: 4
                Key { text: "Reset page"; onClicked: sheet.choose({verb:"resetLayout"}) }
                Key { text: "Reset all pages"; onClicked: sheet.choose({verb:"resetPages"}) }
                Key {
                    text: "Undo reset"; enabled: !!sheet.host.undoLayout.page
                    onClicked: sheet.choose({verb:"undoLayout"})
                }
            }
            Key {
                visible: sheet.action==="runAction"; text: "Edit action…"
                onClicked: { sheet.close(); sheet.host.editAction(sheet.custom.uid) }
            }
            Item { Layout.fillWidth: true }
            Key { text: sheet.confirm ? "Cancel" : "Close"; onClicked: sheet.close() }
            Key {
                objectName: "confirmCommand"
                kind: (sheet.action==="lfsReview" && sheet.caution) || ["discard","trash","hardReset","drop","pop","abort","skip","deleteAction","ours","theirs","workRemove","workPrune",
                       "remoteDelete","remotePrune","deleteTag","dropCommit","interactive","reword","moduleDeinit","moduleDelete","clearStash","restoreFile","resetOther","branchDelete"].includes(sheet.action) ?
                      Key.Danger : sheet.caution ? Key.Command : Key.Primary
                visible: !!sheet.confirm; text: sheet.action==="reset" && sheet.values.extra==="hard" ? "Review file loss…" : sheet.confirm; enabled: sheet.valid && !sheet.work.writing
                onClicked: sheet.accept()
            }
        }
    }
}

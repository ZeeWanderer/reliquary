.pragma library
.import Reliquary.Desktop as Desktop

// Qt maps Ctrl to Command and Meta to physical Control on macOS.
// Leave Hide, application switching and window cycling to the system.
const mac = Qt.platform.os==="osx"
const control = mac ? "Meta+" : "Ctrl+"
const nextTab = control+"Tab"
const previousTab = control+"Shift+Tab"
const fullscreen = mac ? "Meta+Ctrl+F" : ""
const minimize = mac ? "Ctrl+M" : ""
const extendClick = mac ? "⇧click" : "Shift+click"
const extendRange = mac ? "⇧↑ / ↓" : "Shift+↑ / ↓"

function display(text) {
    if (!text || !text.includes("+")) return text
    if (text==="Ctrl+click") return mac ? "⌘click" : text
    return Desktop.ShortcutText.nativeText(text) || text
}

// ID, label, symbol, availability, shortcut. Placement is an independent policy.
const toolbarGroups = [["fetch","pull","push"],["stash","patch"],["actions"]]
const toolbarIds = [].concat(...toolbarGroups)
function group(id) { return toolbarGroups.findIndex(ids=>ids.includes(id)) }
const direct = {fetch:"Ctrl+Down",pull:"Ctrl+Shift+Down",push:"Ctrl+Shift+Up"}
const integration = {ff:"Fast-forward only",merge:"Merge",rebase:"Rebase"}
function pullChoices() { return Object.values(integration) }
function pullName(id) { return integration[id] || "" }
function pullId(name) { return Object.keys(integration).find(id=>integration[id]===name) }
const application = [["settings","shortcuts","ssh"],["workspaces"],["configFolder","cacheFolder"],["about","quit"]]
const projectTools = ["folder","terminal","editor"]
const repositoryMenu = ["refresh","remote","identity","stats","lfs","cleanup","repoSettings"]
const entries = [
    ["workspaces","Workspaces","","always"],
    ["repositories","Repositories","", "always","Ctrl+R"],
    ["open","Open repository","", "always","Ctrl+O"],
    ["init","Create repository","", "always"],
    ["clone","Clone repository","", "always"],
    ["head","Go to HEAD","head","project",mac ? "Ctrl+Shift+H" : "Ctrl+H"],
    ["focusBranch","Toggle current branch history","filter","project"],
    ["branch","Create branch","newBranch","working"],
    ["switch","Switch branch","","working"],
    ["fetch","Fetch","fetch","project"],
    ["pull","Pull","pull","working"],
    ["push","Push","push","project"],
    ["stash","Stash changes","stash","working"],
    ["patch","Apply patch","patch","working"],
    ["repoSettings","Repository settings","settings","project"],
    ["folder","Open folder","open","project","Ctrl+E"],
    ["terminal","Open terminal","terminal","always",control+"`"],
    ["editor","Open in editor","editor","working"],
    ["actions","Custom actions","bolt","project"],
    ["log","Operations","log","always"],
    ["lfs","Git LFS","","working"],
    ["cleanup","Repository maintenance","","project"],
    ["stats","Contributors","stats","project"],
    ["palette","Find command","search","always","Ctrl+Shift+P"],
    ["settings","Settings","settings","always","Ctrl+,"],
    ["refresh","Refresh","","project","F5"],
    ["copy","Copy selected commit ID","","commit"],
    ["blameFile","Blame a file at revision","","commit"],
    ["tree","Browse files at revision","","commit","Ctrl+B"],
    ["search","Search history","","project","Ctrl+Shift+F"],
    ["compare","Compare revisions","","commit"],
    ["tag","Create tag","","commit"],
    ["detach","Check out selected revision","","commit"],
    ["merge","Merge selected revision","","commit"],
    ["rebase","Rebase onto selected revision","","commit"],
    ["cherry-pick","Cherry-pick selected revision","","commit"],
    ["revert","Revert selected revision","","commit"],
    ["reset","Reset to selected revision","","commit"],
    ["upstream","Set upstream","","working"],
    ["remote","Add remote","","project"],
    ["worktree","Add linked worktree","","commit"],
    ["submodules","Initialize and update submodules","","working"],
    ["tools","Open externally","","project"],
    ["identity","Local Git identity","","project"],
    ["pages","Manage layouts","","project"],
    ["newAction","New custom action","","always"],
    ["reopen","Reopen closed project","","always","Ctrl+Shift+T"],
    ["closeRight","Close tabs to the right","","project"],
    ["closeOthers","Close other tabs","","project"],
    ["moveLeft","Move project left","","project"],
    ["moveRight","Move project right","","project"],
    ["shortcuts","Keyboard shortcuts","","always","F1"],
    ["ssh","SSH identities","","always"],
    ["configFolder","Open configuration folder","","always"],
    ["cacheFolder","Open cache folder","","always"],
    ["about","About Refspec","","always"],
    ["quit","Quit","","always","Ctrl+Q"]
]

function key(id) {
    return entries.find(entry=>entry[0]===id)?.[4] || ""
}
function shortcut(id) { return display(key(id)) }
function toolbar(order) {
    const keys=toolbarIds.map(id=>entries.find(e=>e[0]===id))
    const ids=Array.from(new Set((order || "").split(" ")))
    return ids.map(id=>keys.find(e=>e[0]===id)).filter(e=>!!e).concat(keys.filter(e=>!ids.includes(e[0])))
}
function label(id) {
    const command=entries.find(a=>a[0]===id)
    return command ? command[1] : ({"apply":"Apply and keep","pop":"Pop stash","drop":"Drop stash","amend":"Amend commit",
        "continue":"Continue","skip":"Skip current patch","abort":"Abort operation","resolved":"Mark resolved",
        "ours":"Use current · stage 2","theirs":"Use incoming · stage 3",
        "commitOptions":"Commit options","trash":"Move untracked file to Trash","hardReset":"Review file loss","ignoreReview":"Review ignore rule","patchReview":"Review patch","discard":"Discard working changes","ignore":"Add ignore rule","mergetool":"Run external merge tool",
        "lfsSetup":"Set up Git LFS","lfsTrack":"Track with Git LFS","lfsFetch":"Fetch LFS objects","lfsPull":"Pull LFS content",
        "lfsPush":"Push LFS objects","lfsList":"List LFS locks","lfsLocks":"LFS locks","lfsLock":"Lock a file",
        "lfsUnlock":"Release a lock","lfsReview":"Review Git LFS action",
        "rename":"Rename branch","setTracking":"Set upstream","branchDelete":"Delete merged branch",
        "branchDescription":"Branch description","mergeTarget":"Choose a revision to merge","resetOther":"Reset branch","fastForward":"Fast-forward branch",
        "remoteEdit":"Edit remote","pushURL":"Change push URL","remotePrune":"Prune remote","remoteDelete":"Remove remote",
        "workRemove":"Remove worktree","workPrune":"Prune expired registrations","lockWorktree":"Lock worktree",
        "unlockWorktree":"Unlock worktree","deleteTag":"Delete local tag","deleteRemoteBranch":"Delete remote branch","finishFlow":"Finish Git Flow branch",
        "interactive":"Interactive rebase","reword":"Reword commit","dropCommit":"Drop commit",
        "trust":"Repository ownership","hiddenPaths":"Assumed unchanged","hideFile":"Assume unchanged","showFile":"Resume tracking changes",
        "createPR":"Create pull request",
        "moduleAdd":"Add submodule","moduleURL":"Change module URL","moduleLocalURL":"Sync local URL","moduleBranch":"Set tracked branch",
        "moduleSync":"Update submodules","moduleUpdate":"Update submodule","moduleMove":"Move submodule","moduleDelete":"Remove submodule",
        "moduleDeinit":"Deinitialize submodule",
        "stashFileApply":"Apply stashed change","fromStash":"Branch from stash","clearStash":"Clear all stashes",
        "stashPaths":"Stash selected paths",
        "containing":"Containing branches and tags","restoreFile":"Restore working file",
        "runAction":"Run custom action","deleteAction":"Remove custom action"})[id] || id
}
function reason(item, browser, includeWait=true) {
    const work=browser.workspace
    if (item[3]!=="always" && browser.current<0) return "Open a project"
    if (["head","branch","stats","focusBranch"].includes(item[0]) && !browser.head) return "No checked-out revision"
    if (work.bare && (item[3]==="working" || ["merge","rebase","cherry-pick","revert","reset","detach"].includes(item[0])))
        return "Requires a working tree"
    if (item[3]==="commit" && browser.selected<0) return "Select a commit"
    if (!includeWait) return ""
    if (item[0]==="tree" && browser.busy) return "Wait for the selected revision"
    if (item[0]==="quit" && work.writing) return "Wait for the current operation"
    if (work.writing && !application.some(group=>group.includes(item[0])) && !["log","palette","copy"].includes(item[0])) return "Wait for the current operation"
    return ""
}
function expand(text, values) {
    return text.replace(/\{([A-Za-z_][A-Za-z0-9_]*)\}/g,(m,key)=>Object.prototype.hasOwnProperty.call(values,key)?String(values[key] ?? ""):m)
}

function inputProblem(action) {
    const used=new Set(["repo","branch","id","tag","ref","file","remote","input","choice","checked","custom","__proto__","prototype","constructor"])
    for (const field of action.inputs || []) {
        if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(field.name) || used.has(field.name))
            return "Use unique input names starting with a letter or underscore."
        if (field.type==="Choice" && !(field.options || "").split("|").every(s=>s.trim()))
            return "Fill every choice, separated by |."
        used.add(field.name)
    }
    return ""
}

.pragma library
.import "Actions.js" as Actions

function marked(symbol,entry) {
    if (entry) entry.symbol=symbol
    return entry
}

function range(win,history,ids) {
    const browser=history.browser, work=browser.workspace
    const count=ids.length+" commits", writable=!work.writing && !work.bare && !work.operation
    const operation=(label,verb,group=false,danger=false)=>{
        const action=Actions.item(label,()=>work.prepare(verb,{id:ids[0],ids,subject:count}),"",group,danger)
        if (ids.length>256) action.reason="Select up to 256 commits"
        return action
    }
    const copy=(label,field)=>Actions.item(label,()=>browser.copyCommits(ids,field))
    return [
        marked("split",Actions.item("Compare range endpoints",()=>{
            history.rangeEnd=-1
            browser.reveal(ids[0],ids[ids.length-1])
        })),
        writable && marked("commit",operation("Cherry-pick "+count+"…","cherry-pick",true)),
        writable && browser.head && !ids.includes(browser.head) && marked("merge",operation("Merge "+count+"…","merge")),
        writable && marked("refresh",operation("Revert "+count+"…","revert",false,true)),
        marked("patch",Actions.item("Save as patches…",()=>win.savePatches(ids),"",true)),
        marked("copy",Actions.item("Copy "+ids.length+" commit IDs",()=>browser.copyText(ids.join("\n")),"",true)),
        marked("more",Actions.submenu("Copy",[
            Actions.item("Copy summaries",()=>browser.copyCommits(ids,"summary"),"Ctrl+C"),copy("Copy subjects","subject"),copy("Copy messages","message")
        ]))
    ]
}

function references(history,id) {
    const kinds={current:"Current",heads:"Local",remotes:"Remote",tags:"Tag"}
    return (history.decorations[id] || []).map(ref=>{
        const row=history.reference(ref)
        if (row.ref<0) return false
        const item=Actions.submenu(kinds[ref.kind]+"  ·  "+ref.name,()=>history.navigation.menuFor(row,true))
        item.refKind=ref.kind
        return item
    })
}

function single(win,history,entry,index) {
    const browser=history.browser, work=browser.workspace
    const id=entry.id, other=browser.commit.id, head=browser.head
    const target={id,subject:entry.subject}
    const active=head===id, parents=entry.parents || []
    const writable=!work.writing && !work.bare && !work.operation
    const integrate=writable && head && !active && !entry.onHead
    const rewrite=writable && browser.headBranch && (active || entry.onHead || !entry.reachKnown) && parents.length<2
    const copy=(label,value)=>Actions.item(label,()=>browser.copyText(value))
    const field=(label,key)=>Actions.item(label,()=>browser.copyCommits([id],key))
    const prepare=(title,action,group=false,danger=false)=>Actions.item(title,()=>work.prepare(action,target),"",group,danger)
    const replay=(label,mode)=>Actions.item(label,()=>work.prepare("interactive",{
        id:mode==="edit" ? id : parents[0],subject:entry.subject,change:id,mode
    }))
    const refs=Actions.entries(references(history,id))
    const issues=work.issueLinks(entry.subject+(other===id ? "\n"+browser.message : ""))
    return [
        marked("log",Actions.item("Review commit",()=>history.pick(index,false))),
        marked("external",Actions.item("Open separate inspector",()=>win.inspect(entry,false))),
        marked("open",Actions.item("Browse files here",()=>win.showTree(index),"Ctrl+B")),
        marked("split",Actions.submenu("Compare",[
            !active && head && Actions.item("Compare with HEAD",()=>browser.reveal(id,head),other===head ? "Ctrl+click" : ""),
            other && other!==id && other!==head && Actions.item("Compare with selected",()=>browser.reveal(id,other),"Ctrl+click"),
            !work.bare && Actions.item("Compare with working tree",()=>win.inspect(entry,true)),
            ...parents.map((parent,i)=>Actions.item("Compare with parent "+(i+1),()=>browser.reveal(id,parent))),
            Actions.item("Compare revisions…",()=>win.compareRevisions({id}),"",true)
        ])),
        marked("head",Actions.submenu("Navigate",[
            entry.fileAtCommit && Actions.item("Open "+entry.fileAtCommit,()=>win.showTree(index,entry.fileAtCommit)),
            ...parents.map((parent,i)=>Actions.item(i ? "Go to parent "+(i+1)+"  ·  "+parent.slice(0,8) : "Go to first parent",
                                                   ()=>history.jumpTo(parent),i ? "" : "Alt+↓")),
            Actions.item("History by this author",()=>browser.search("author",entry.author)),
            prepare("Containing branches and tags…","containing")
        ])),
        refs.length===1 ? Object.assign(refs[0],{group:true}) : marked("branch",Actions.submenu("References",refs,true)),
        !work.writing && marked("plus",Actions.submenu("Create",[
            writable && prepare("Create branch here…","branch"),
            prepare("Create tag here…","tag"),prepare("Add worktree here…","worktree")
        ],!refs.length)),
        writable && !active && marked("commit",prepare("Check out detached…","detach")),
        writable && marked("merge",Actions.submenu("Integrate",[
            !active && prepare("Cherry-pick…","cherry-pick"),
            integrate && prepare("Merge into current branch…","merge"),
            integrate && browser.headBranch && prepare("Rebase onto this commit…","rebase"),
            prepare("Revert commit…","revert",true,true)
        ])),
        writable && marked("rewrite",Actions.submenu("Rewrite history",[
            rewrite && prepare("Interactive rebase from here…","interactive"),
            rewrite && replay("Edit commit…","edit"),
            rewrite && prepare("Reword commit…","reword"),
            rewrite && parents.length && replay("Squash into parent…","squash"),
            rewrite && parents.length && replay("Fix up parent…","fixup"),
            rewrite && prepare("Drop commit…","dropCommit",true,true),
            !active && prepare("Reset to this commit…","reset",!rewrite,true)
        ])),
        !work.writing && browser.remotes.length && marked("push",prepare("Push revision…","pushRevision",true)),
        marked("down",Actions.submenu("Export",[
            Actions.item("Save as patch…",()=>win.savePatches([id])),
            Actions.item("Save archive…",()=>win.saveRevision(id,""))
        ],work.writing || !browser.remotes.length)),
        marked("external",Actions.submenu("Issues",issues.map(item=>Actions.item("Open "+item.label,()=>work.launch("issue",item.url))))),
        marked("bolt",Actions.submenu("Custom actions",win.objectActions("Commit",target))),
        marked("copy",Actions.item("Copy commit ID",()=>browser.copyText(id),"",true)),
        marked("more",Actions.submenu("Copy",[
            Actions.item("Copy summary",()=>browser.copyText(id.slice(0,10)+" - "+entry.subject),other===id ? "Ctrl+C" : ""),
            copy("Copy short ID",id.slice(0,10)),copy("Copy subject",entry.subject),
            field("Copy message","message"),
            Actions.item("Copy author",()=>browser.copyCommits([id],"author"),"",true),
            copy("Copy author date",entry.authorDate),
            field("Copy committer","committer"),copy("Copy committer date",entry.commitDate),
            entry.fileAtCommit && copy("Copy historical path",entry.fileAtCommit)
        ]))
    ]
}

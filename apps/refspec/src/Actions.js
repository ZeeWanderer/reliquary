.pragma library

function item(label,run,key="",group=false,danger=false) {
    return {label,run,key,group,danger}
}
function entries(options) {
    return options.filter(a=>a && (a.run || a.children))
}
function submenu(label,options,group=false) {
    const children=typeof options==="function" ? options : entries(options)
    return (typeof children==="function" || children.length) && {label,children,group}
}
function edit(field) {
    return [
        !field.readOnly && field.canUndo && item("Undo",()=>field.undo(),"Ctrl+Z"),
        !field.readOnly && field.canRedo && item("Redo",()=>field.redo(),"Ctrl+Shift+Z"),
        !field.readOnly && field.selectedText && item("Cut",()=>field.cut(),"Ctrl+X",true),
        field.selectedText && item("Copy",()=>field.copy(),"Ctrl+C"),
        !field.readOnly && field.canPaste && item("Paste",()=>field.paste(),"Ctrl+V"),
        field.length && item("Select all",()=>field.selectAll(),"Ctrl+A",true)
    ]
}
function path(browser,name) {
    return [
        item("Copy path",()=>browser.copyText(name),"",true),
        item("Copy absolute path",()=>browser.copyText(browser.workspace.root+"/"+name))
    ]
}

// Selection leads the preview so rapid stepping can supersede a slow read.
function fileIndex(source) {
    return source.pendingFile>=0 ? source.pendingFile : source.file
}

function fileKeys() {
    return [["Files","Previous or next file","↑ / ↓"],["Files","Open selected file","Return"]]
}

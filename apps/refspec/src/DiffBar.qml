pragma ComponentBehavior: Bound
import QtQuick
import "Commands.js" as Commands
import QtQuick.Layouts
import "Actions.js" as Actions

RowLayout {
    id: bar
    required property var pane
    readonly property var opts: pane.work.diffOptions
    readonly property bool textDiff: !pane.mediaPreview && pane.rows.length>0
    readonly property bool patch: textDiff || pane.pagedDiff
    readonly property bool readable: textDiff || pane.paged
    readonly property bool navigation: pane.blocks.length>0
    readonly property bool unlocked: !pane.loading && !pane.work.writing
    readonly property string reading: {
        if (textDiff) return pane.source.summary
        if (pane.limited) return pane.source.previewLimit
        const media=pane.source.media
        if (media.type==="paged") return media.mode
        if (media.type==="gitlink") return "Submodule"
        if (media.sides?.length===2) {
            const delta=media.sides[1].size-media.sides[0].size
            if (!delta && !media.sides.some(s=>s.absent)) return "Same size"
            return (delta>0 ? "+" : "")+delta.toLocaleString(Qt.locale(),"f",0)+" B"
        }
        if (!pane.title) return ""
        if (pane.readError) return "Read failed"
        return pane.filtered ? "Filtered" : pane.source.summary ? "No text diff" : ""
    }
    spacing: 3
    function toggle(key) { pane.display({[key]:!opts[key]}) }
    function control(id,label,run,minWidth,enabled=true,lit=null,key="",group=false,detail="") {
        // Stored text preferences don't describe a binary or image comparison.
        const applicable=enabled && (!pane.mediaPreview || pane.paged || id==="external")
        return {id,label,run,minWidth,enabled:applicable,lit:lit===null ? null : applicable && lit,key,group,detail}
    }
    readonly property var tools: [
        control("firstChange","First change",()=>pane.move(0),618,navigation,null,"Ctrl+Alt+Home"),
        control("prevChange","Previous change",()=>pane.move(pane.block-1),326,navigation,null,"Ctrl+Alt+Up"),
        control("nextChange","Next change",()=>pane.move(pane.block+1),326,navigation,null,"Ctrl+Alt+Down"),
        control("lastChange","Last change",()=>pane.move(pane.blocks.length-1),618,navigation,null,"Ctrl+Alt+End"),
        control("line","Go to line…",()=>pane.locate(),424,readable,null,"Ctrl+G"),
        control("contextLess","Less context",()=>pane.display({contextLines:pane.contextLines-1}),695,
                patch && !opts.fullText && pane.contextLines>1,null,"",true,pane.contextLines+" lines of context"),
        control("contextMore","More context",()=>pane.display({contextLines:pane.contextLines+1}),695,
                patch && !opts.fullText && pane.contextLines<100,null,"",false,pane.contextLines+" lines of context"),
        control("full","Show entire file",()=>toggle("fullText"),552,patch || !!opts.fullText,!!opts.fullText),
        control("syntax","Syntax highlighting",()=>pane.display({colors:opts.colors===false}),782,
                readable,opts.colors!==false,"",true),
        control("wrap","Wrap long lines",()=>pane.setWrap(!pane.wrap),824,
                readable && !pane.pageView?.incomplete,pane.wrap,"",false,
                pane.pageView?.incomplete ? "Wrapping stays on for lines longer than a reading window" : ""),
        control("marks","Show spaces and tabs",()=>toggle("marks"),738,readable,!!opts.marks),
        control("spaces","Ignore whitespace changes",()=>toggle("ignoreSpaces"),510,
                patch || !!opts.ignoreSpaces,!!opts.ignoreSpaces,"",false,"Also hides blank-line changes"),
        control("split","Side-by-side view",()=>pane.setSplit(!pane.sideBySide),490,
                pane.width>=640 && textDiff,pane.paired,"",true,"Requires a pane at least 640 px wide"),
        pane.paged && pane.editOriginal ?
            control("external","Open in editor",()=>pane.work.launch("editor",pane.entry.name),868,true,null,"",true,pane.title) :
            control("external","Open external diff",()=>pane.source.openDiff(),868,
                    !!pane.title && !pane.source.snapshotLimited && pane.source.media.type!=="gitlink",
                    null,"Ctrl+Shift+D",true,"Compare two read-only snapshots")
    ]
    // Follow the actual toolbar operation even when it moves into overflow.
    Instantiator {
        model: ["firstChange","prevChange","nextChange","lastChange","line","external"]
        delegate: Hotkey {
            required property string modelData
            readonly property var tool: bar.tools.find(t=>t.id===modelData)
            host: bar.Window.window; scope: "Diff"
            sequence: tool.key; label: tool.label
            autoRepeat: modelData.endsWith("Change")
            available: bar.pane.keys && bar.unlocked && tool.enabled
            onActivated: tool.run()
        }
    }
    function exposed(item) {
        return width>=item.minWidth && (item.id!=="split" || pane.width>=640)
    }
    function menu() {
        const entries=[]
        for (const t of tools) {
            if (exposed(t) || !t.enabled) continue
            entries.push(Actions.item(t.label,t.run,t.key || (t.lit ? "✓" : ""),t.group))
        }
        if (!pane.mediaPreview || pane.pagedDiff) entries.push(Actions.item("Ignore CR at line ends",()=>toggle("ignoreCR"),opts.ignoreCR ? "✓" : "",true))
        if (pane.historical || (pane.localPatch && !pane.filtered && pane.rows.length)) entries.push(Actions.item("Save file patch…",()=>pane.savePatch(),"",true))
        if (pane.rows.length) {
            entries.push(Actions.item("Copy displayed text",()=>pane.copyDiff(),"",true))
            if ((pane.localPatch && !pane.filtered) || pane.historical)
                entries.push(Actions.item("Copy file as patch",()=>pane.source.copyPatch()))
            if (pane.chosen.length) entries.push(Actions.item("Clear selected lines",()=>{ pane.chosen=[]; pane.startLine=null }))
        }
        bar.Window.window.showMenu(more,Qt.point(0,more.height+4),"Comparison",entries)
    }
    Label {
        id: path
        Layout.fillWidth: true; Layout.minimumWidth: 42
        font.bold: true; font.pixelSize: 14
        text: bar.pane.title || "Comparison"; elide: Text.ElideMiddle
        HoverHandler { id: overPath }
        Tip { shown: overPath.hovered; text: path.text; detail: bar.pane.source.summary }
    }
    Meter {
        objectName: "diffSummary"
        visible: bar.width>=970
        Layout.preferredWidth: 128; Layout.preferredHeight: 29; Layout.rightMargin: 6
        pixelSize: 12; inset: 6
        text: bar.reading
        backlight: bar.pane.limited ? Readout.Amber : bar.pane.readError && !bar.textDiff ? Readout.Red : Readout.Mint
    }
    component Tool: Key {
        Layout.preferredWidth: 30; Layout.preferredHeight: 31
    }
    Tool { visible: bar.pane.compactReview; symbol: "prev"; hint: "Previous file"; onClicked: bar.pane.stepFile(-1) }
    Tool { visible: bar.pane.compactReview; symbol: "next"; hint: "Next file"; onClicked: bar.pane.stepFile(1) }
    Repeater {
        // The hardware order is fixed. Changing an option updates the
        // binding on the existing key and preserves pointer and keyboard focus.
        model: bar.tools.length
        delegate: Tool {
            required property int index
            readonly property var modelData: bar.tools[index]
            visible: bar.exposed(modelData)
            objectName: "diff-"+modelData.id
            symbol: modelData.id; lit: modelData.lit
            available: modelData.enabled
            blocked: !bar.unlocked
            Layout.leftMargin: modelData.group ? 12 : 0
            KeySeparator { x: -8; visible: parent.modelData.group }
            hint: modelData.label; hintDetail: Commands.display(modelData.key) || modelData.detail
            onClicked: modelData.run()
        }
    }
    Tool {
        id: more
        objectName: "diffMore"; symbol: "more"; hint: "Comparison options"
        blocked: !bar.unlocked
        available: !!bar.pane.title && (!bar.pane.mediaPreview || bar.pane.pagedDiff || bar.pane.historical || bar.tools.some(t=>t.enabled && !bar.exposed(t)))
        onClicked: bar.menu()
    }
    Tool {
        objectName: "focusDiff"; symbol: "max"
        hint: bar.pane.expanded ? "Restore panels" : "Focus comparison"
        lit: bar.pane.expanded; onClicked: bar.pane.focusComparison()
    }
}

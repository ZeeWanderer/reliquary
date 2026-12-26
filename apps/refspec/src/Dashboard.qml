pragma ComponentBehavior: Bound
import QtQuick
import "Commands.js" as Commands
import QtQuick.Templates as T
import QtQuick.Layouts

Item {
    id: desk
    required property var browser
    readonly property bool reviewHeld: history.reviewHeld || (preview && patch.reviewHeld)
    property alias hiddenHistory: history.hidden
    property real leftRatio: 0.18
    property real rightRatio: 0.27
    property real detailsRatio: 0.51
    readonly property var selected: browser.commit
    readonly property var parents: selected.parents || []
    signal command(string action)
    function goToHead() { refs.locateHead(); history.jumpTo(browser.head) }
    function focusTable() { history.focusTable() }
    function find() { history.find() }
    function limit(low,value,high) { return Math.min(high,Math.max(low,value)) }
    readonly property bool preview: browser.file>=0
    readonly property bool focused: preview && patch.expanded
    readonly property string base: browser.comparisonBase || parents[browser.parentIndex] || "empty tree"
    function leaveFocus() {
        if (focused) { patch.focusComparison(); changed.focusList() }
    }
    function back() {
        if (focused) leaveFocus()
        else { browser.back(); history.focusTable() }
    }
    onPreviewChanged: if (!preview) patch.expanded=false
    Connections {
        target: desk.browser
        function onLeavingReview() {
            desk.browser.saveReview({expanded:desk.focused,files:changed.offset,diff:patch.offset,
                                     filter:history.draft,paths:changed.reviewing,graph:history.reading})
        }
        function onRestoreReview(position) {
            history.draft=position.filter
            if (desk.preview) patch.expanded=position.expanded
            changed.restore(position.files)
            if (desk.preview) patch.restore(position.diff)
            if (!desk.visible || desk.focused) return
            if (position.paths) changed.focusList()
            else if (position.graph) history.focusTable()
        }
    }

    Navigation {
        id: refs
        onCommand: action=>desk.command(action)
        visible: !desk.focused; browser: desk.browser
        width: Math.round(desk.limit(168,desk.width*desk.leftRatio,Math.min(desk.width*0.3,desk.width-605)))
        height: parent.height
    }
    Divider {
        id: left
        objectName: "navigationDivider"
        visible: !desk.focused; x: refs.width; height: parent.height
        onShift: delta => desk.leftRatio=desk.limit(168/desk.width,(refs.width+delta)/desk.width,0.30)
        onReset: desk.leftRatio=0.18
    }
    History {
        id: history
        navigation: refs
        visible: !desk.focused; browser: desk.browser
        anchors.left: left.right; anchors.right: parent.right
        readonly property real maxHeight: desk.height-split.height-215
        height: Math.round(desk.limit(164,desk.height*desk.detailsRatio,maxHeight))
        onReview: changed.focusList()
    }
    Divider {
        id: split
        objectName: "historyDivider"
        visible: !desk.focused; across: true
        x: history.x; y: history.height; width: history.width
        onShift: delta => desk.detailsRatio=desk.limit(164,history.height+delta,history.maxHeight)/desk.height
        onReset: desk.detailsRatio=0.51
    }
    Panel {
        id: list
        readonly property bool compact: width<284
        visible: !desk.focused
        x: history.x; y: split.y+split.height
        width: Math.round(desk.limit(212,history.width*desk.rightRatio,Math.min(history.width*0.5,history.width-348)))
        height: desk.height-y
        titleBar: RowLayout {
            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 7; spacing: 4
            Meter {
                Layout.preferredWidth: list.compact ? 80 : 108; Layout.preferredHeight: 29
                Layout.minimumWidth: 0
                backlight: Readout.Amber
                pixelSize: list.compact ? 12 : 14
                text: (desk.selected.id || "").slice(0,list.compact ? 8 : 10)
                Tip { shown: shaHover.hovered; text: desk.selected.id || "" }
                HoverHandler { id: shaHover }
            }
            Item { Layout.fillWidth: true }
            Key {
                objectName: "detachCommit"; symbol: "external"; hint: "Open separate inspector"
                enabled: !!desk.selected.id
                onClicked: desk.Window.window.inspect(desk.selected,false)
            }
            Key {
                objectName: "revisionFiles"; text: list.compact ? "" : "Files"; symbol: list.compact ? "open" : ""; hint: "Browse all files at this commit   "+Commands.shortcut("tree")
                available: !!desk.selected.id; blocked: desk.browser.busy
                onClicked: desk.Window.window.command("tree")
            }
            Key {
                text: list.compact ? "" : "Details"; symbol: list.compact ? "log" : ""
                hint: "Show commit details"; lit: !!desk.selected.id && !desk.preview; enabled: desk.preview
                onClicked: desk.back()
            }
        }
        Label {
            visible: list.height>=260
            x: 12; width: parent.width-24; height: 30; font.weight: Font.Bold
            text: desk.selected.subject || (desk.selected.id ? "(no subject)" : "")
            Tip { shown: subjectHover.hovered; text: parent.text }
            HoverHandler { id: subjectHover }
        }
        RowLayout {
            anchors { left: parent.left; right: parent.right; leftMargin: 12; rightMargin: 6 }
            id: parentChooser
            y: list.height>=260 ? 30 : 2; height: 30; spacing: 3; visible: !!desk.selected.id
            Label {
                Layout.fillWidth: true; font.pixelSize: 12; mono: true; color: "#8dc6e6"
                text: desk.browser.comparisonBase ? "Base "+desk.base.slice(0,9) :
                      desk.parents.length ? "Parent "+(desk.parents.length>1 ? (desk.browser.parentIndex+1)+"  " : "")+desk.base.slice(0,9) :
                      desk.browser.boundary ? "Shallow boundary" : desk.browser.busy || desk.browser.error ? "" : "Initial commit"
            }
            Key {
                visible: !!desk.browser.comparisonBase
                objectName: "swapComparison"; text: "Swap"; onClicked: desk.browser.swapComparison()
            }
            Key {
                visible: !!desk.browser.comparisonBase
                text: "Reset"; onClicked: desk.browser.compareTo("")
            }
            Key {
                visible: desk.parents.length>1 && !desk.browser.comparisonBase
                symbol: "prev"; hint: "Previous parent"; enabled: desk.browser.parentIndex>0
                onClicked: desk.browser.select(desk.browser.selected,desk.browser.parentIndex-1)
            }
            Key {
                visible: desk.parents.length>1 && !desk.browser.comparisonBase
                symbol: "next"; hint: "Next parent"; enabled: desk.browser.parentIndex+1<desk.parents.length
                onClicked: desk.browser.select(desk.browser.selected,desk.browser.parentIndex+1)
            }
        }
        Changes { id: changed; anchors.fill: parent; anchors.topMargin: parentChooser.y+33; browser: desk.browser }
    }
    Divider {
        id: right
        visible: !desk.focused; x: list.x+list.width; y: list.y; height: list.height
        onShift: delta => desk.rightRatio=desk.limit(212/history.width,(list.width+delta)/history.width,0.5)
        onReset: desk.rightRatio=0.27
    }
    Panel {
        id: details
        visible: !desk.preview
        x: right.x+right.width; y: list.y; width: desk.width-x; height: list.height
        readonly property var pair: desk.browser.endpoints
        readonly property var moved: [pair.base,pair.target].filter(endpoint=>endpoint?.ref &&
            desk.browser.refs.find(r=>r.kind+"/"+r.name===endpoint.ref)?.id!==endpoint.id)
        property bool commits: false
        Connections { target: desk.browser; function onSelectionChanged() { details.commits=false } }
        titleBar: RowLayout {
            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 6
            Legend { text: desk.browser.comparisonBase ? "Comparison" : "Commit" }
            Item { Layout.fillWidth: true }
            Key {
                visible: !!desk.browser.comparisonBase; lit: details.commits; objectName: "compareCommits"
                text: "Commits"
                onClicked: {
                    details.commits=!lit
                    if (details.commits && !desk.browser.range.rows) desk.browser.readRange()
                }
            }
            Key {
                visible: !!desk.browser.comparisonBase; text: "Endpoints…"
                onClicked: desk.Window.window.compareRevisions({id:desk.selected.id,ref:details.pair.target?.ref,base:details.pair.base})
            }
        }
        ColumnLayout {
            anchors.fill: parent; visible: details.commits
            readonly property var results: desk.browser.range
            Label {
                Layout.fillWidth: true; leftPadding: 10
                text: desk.browser.busy ? "Reading commits…" : desk.browser.error || (parent.results.rows ?
                    "Base only  "+parent.results.left+"     Target only  "+parent.results.right+"     Common  "+
                    ((parent.results.common || []).map(s=>s.slice(0,10)).join(", ") || "none")+
                    (Number(parent.results.left)+Number(parent.results.right)>512 ? "   ·   First 512" : "") : "")
            }
            Item {
                Layout.fillWidth: true; Layout.fillHeight: true
                ListView {
                    id: rangeList; objectName: "rangeCommits"
                    anchors.fill: parent; clip: true
                    model: visible ? desk.browser.range.rows || [] : []
                    delegate: Label {
                        required property var modelData
                        width: rangeRail.rowWidth; height: 30; leftPadding: 10
                        color: modelData.side==="Base" ? "#abc4f0" : "#ffc476"
                        text: modelData.side+"   "+modelData.id.slice(0,10)+"   "+modelData.subject
                        TapHandler { onTapped: desk.browser.reveal(parent.modelData.id) }
                    }
                }
                Rail { id: rangeRail; view: rangeList }
            }
        }
        Flickable {
            id: inspectorText; visible: !details.commits
            T.ContextMenu.onRequested: p=>{
                if (desk.selected.id) history.menu(inspectorText,p,desk.selected,desk.browser.selected)
            }
            anchors.fill: parent; clip: true
            contentHeight: copy.height+28; boundsBehavior: Flickable.StopAtBounds
            Connections { target: desk.browser; function onSelectionChanged() { inspectorText.contentY=0 } }
            Column {
                id: copy
                x: 15; y: 14; width: parent.width-32; spacing: 11
                component Paragraph: Label {
                    width: parent.width; visible: !!text; wrapMode: Text.Wrap; elide: Text.ElideNone
                }
                Column {
                    visible: !!desk.browser.comparisonBase
                    width: parent.width; spacing: 6
                    readonly property var from: visible ? desk.browser.history?.row(desk.browser.history.position(desk.base)) : null
                    Key {
                        visible: details.moved.length>0
                        text: "Reference moved · Refresh endpoints…"
                        onClicked: {
                            const resolve=e=>desk.browser.refs.find(r=>r.kind+"/"+r.name===e.ref) || e
                            desk.Window.window.compareRevisions({id:resolve(details.pair.target).id,ref:details.pair.target.ref,
                                base:{id:resolve(details.pair.base).id,ref:details.pair.base.ref}})
                        }
                    }
                    Paragraph { text: "FROM    "+desk.base.slice(0,10); mono: true; font.pixelSize: 12; color: "#a7baf1" }
                    Paragraph { text: parent.from?.subject || "(no subject)"; font.pixelSize: 16; font.weight: Font.Bold }
                    Paragraph { text: "TO      "+(desk.selected.id || "").slice(0,10); mono: true; font.pixelSize: 12; color: "#ffc274" }
                }
                Paragraph {
                    text: desk.selected.subject || (desk.selected.id ? "(no subject)" : "")
                    font.pixelSize: 19; font.weight: Font.Black
                }
                Paragraph {
                    leftPadding: authorIcon.active ? 26 : 0
                    height: Math.max(implicitHeight,authorIcon.active ? 19 : 0)
                    Loader {
                        id: authorIcon
                        objectName: "commitMark"
                        active: history.marks && !!desk.selected.authorMark
                        anchors.verticalCenter: parent.verticalCenter
                        sourceComponent: AuthorMark { pattern: desk.selected.authorMark || "" }
                    }
                    text: desk.selected.id ? desk.selected.author+"   ·   "+desk.selected.date : ""
                    color: "#a9b5c3"; font.pixelSize: 13
                }
                Paragraph { text: desk.selected.id || ""; color: "#8dc6e6"; mono: true; font.pixelSize: 12 }
                Paragraph { text: history.tags[desk.selected.id] || ""; color: "#ffbc61" }
                Paragraph { text: desk.browser.error || desk.browser.message; lineHeight: 1.18 }
            }
        }
        Rail { view: inspectorText; visible: inspectorText.visible }
    }
    DiffPane {
        id: patch
        objectName: "review"
        compactReview: !expanded && height<300
        visible: desk.preview
        x: expanded ? 0 : details.x; y: expanded ? 0 : details.y
        width: desk.width-x; height: desk.height-y
        source: desk.browser; work: desk.browser.workspace
        title: desk.browser.files[desk.browser.file]?.path || ""
        leftName: desk.base.slice(0,12); rightName: (desk.selected.id || "").slice(0,12)
        onStepFile: by => {
            const n=desk.browser.files.length
            if (n) desk.browser.compare((Actions.fileIndex(desk.browser)+by+n)%n)
        }
    }
}

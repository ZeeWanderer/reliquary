pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native
import Reliquary.Desktop
import "Stocks.js" as Stocks

ApplicationWindow {
    id: prefs
    readonly property var finish: host.finish
    readonly property string finishName: finish.name
    property var baseline
    property string finishError
    readonly property bool invalid: !!finishError || stale
    property bool stale: false
    property bool editing: false
    property bool reading: false
    property bool saving: false
    readonly property bool pending: reading || saving || checks.request>=0 || picker.visible
    readonly property bool canSave: !pending && !invalid && (!retry || hasKey)
    FinishPreview { id: checks }
    Native.FileDialog {
        id: picker
        title: "Import a Tracker finish"
        nameFilters: ["Tracker finishes (*.json)", "All files (*)"]
        onAccepted: if (prefs.editing) prefs.loadFinish(selectedFile)
    }
    function choose(sample) {
        checks.request=-1
        finishError=sample.error || ""
        if (finishError) return
        if (sample.source!==sample.base) swatches.custom=sample
        host.preview=sample
        if (!stale) error.text=""
    }
    function loadFinish(url) {
        if (!editing) return
        finishError=""
        checks.request=drawer.importFinish(url)
    }
    function resetDraft() {
        checks.request=-1
        reading=true
        error.text="Reading settings…"
        drawer.reloadPreferences()
    }
    function loaded(problem) {
        if (!editing || !reading) return
        reading=false
        if (problem) {
            stale=true
            error.text=problem
            return
        }
        baseline=drawer.preferences
        stock=Stocks.index(baseline.stock)
        compact=baseline.compact
        tab=baseline.tab
        order=baseline.order
        host.preview=null
        swatches.custom=finish.source===finish.base ? null : finish
        stale=false
        finishError=""
        error.text=host.committed.error ? "Saved finish unavailable. Choose a replacement or keep it." : ""
        if (section==="Providers" && visible && active) key.forceActiveFocus()
    }
    readonly property var stockFinish: finish?.stock ?? Materials.builtin("classic").stock
    readonly property var metalFinish: finish?.metal ?? Materials.builtin("classic").metal
    readonly property var marksFinish: finish?.marks ?? Materials.builtin("classic").marks
    readonly property var paperFinish: finish?.paper ?? Materials.builtin("classic").paper
    readonly property var printingFinish: finish?.printing ?? Materials.builtin("classic").printing
    objectName: "preferences"
    required property var drawer
    required property var host
    transientParent: host
    modality: Qt.NonModal
    title: "Settings — Tracker"
    flags: Qt.Window | Qt.FramelessWindowHint
    background: null
    color: "transparent"
    font: host.font
    palette: host.palette
    minimumWidth: 560
    minimumHeight: 490
    property QtObject activeMenu: null
    property bool positioned: false
    property bool retry: false
    property bool batch: false
    property string section: "Appearance"
    property int stock
    property bool compact
    property string tab
    property string order
    property bool removing: false
    readonly property bool hasKey: !!key.text.trim()
    readonly property var media: ["","anime","series","movie","novel","manga"]
    readonly property var labels: ["All media","Anime","Series","Movies","Novels","Manga"]

    function start(resume,all) {
        if (!editing) {
            editing=true
            resetDraft()
            removing=false
            key.clear()
        }
        if (resume) {
            if (visible) hide()
            section = "Providers"
            removing = false
        }
        retry = resume
        batch = all
        if (!positioned) {
            positioned = true
            placement.open(prefs,host.rememberWindow ? "settings" : "",Qt.size(678,539))
        } else if (visibility===Window.Minimized) {
            if (placement.maximized) showMaximized()
            else showNormal()
        } else show()
        raise()
        requestActivate()
        if (section==="Providers") key.forceActiveFocus()
    }
    // The cabinet remains usable while Settings is open. A key must never
    // resume a refresh against a different sheet or a different result set.
    function invalidateRetry() {
        if (!retry) return
        retry = false
        error.text = "Selection changed. Save the key and refresh again."
    }
    Connections {
        target: prefs.drawer
        function onPreferencesLoaded(problem) { prefs.loaded(problem) }
        function onPreferencesSaved(result) { prefs.saved(result) }
        function onFinishReady(ticket,data) {
            if (prefs.editing && checks.take(ticket)) prefs.choose(Materials.resolve(data,checks))
        }
        function onSelectionChanged() { if (!prefs.batch) prefs.invalidateRetry() }
        function onResultsChanged() { if (prefs.batch) prefs.invalidateRetry() }
        function onPathChanged() { prefs.invalidateRetry() }
        function onBusyChanged() { if (prefs.drawer.busy) prefs.invalidateRetry() }
    }
    function save() {
        if (!canSave) return
        saving=true
        error.text="Saving settings…"
        drawer.applyPreferences({stock:Stocks.paper[stock].name,compact,tab,order,
                                 finish:host.preview?.source ?? baseline.finish},baseline,
                                removing || hasKey,removing ? "" : key.text)
    }
    function saved(result) {
        if (!saving) return
        saving=false
        if (result.error) {
            stale=!!result.stale
            error.text=result.error
            return
        }
        baseline=drawer.preferences
        host.preview=null
        if (result.keyFailed) {
            error.text="Settings saved. Key failed. Save to retry."
            return
        }
        const refresh = retry
        close()
        if (refresh) {
            if (batch) drawer.refreshVisible()
            else drawer.refresh()
        }
    }
    onClosing: event => {
        if (saving) { event.accepted=false; return }
        reading=false
        editing=false
        checks.request=-1
        if (picker.visible) picker.close()
        if (stale) drawer.reloadPreferences()
        host.preview=null
    }
    onVisibleChanged: if (!visible) {
        key.clear()
        retry = false
        if (host.visible) host.requestActivate()
    }
    Shortcut { sequence:"Esc"; enabled:prefs.active && !prefs.activeMenu && !picker.visible; onActivated:prefs.close() }
    Shortcut { sequences:[StandardKey.Save]; enabled:prefs.active && !prefs.activeMenu && !picker.visible; onActivated:prefs.save() }
    WindowPlacement { id: placement }
    Cabinet {
        id: cabinet; anchors.fill:parent; host:prefs
        framed:placement.framed; headerHeight:68
    }
    Item {
        x:26; height:68; width:parent.width-166
        TapHandler { onDoubleTapped:placement.toggleMaximized() }
        DragHandler { target:null; onActiveChanged:if (active) prefs.startSystemMove() }
        Row {
            anchors.verticalCenter:parent.verticalCenter; spacing:13
            Image { source:"qrc:/tracker.svg"; sourceSize.width:39; sourceSize.height:39 }
            Ink {
                text:"Settings"; font.bold:true; font.pixelSize:32; serif:true; color:"#ffebc2"
                style:Text.Raised; styleColor:"#14211e"
            }
        }
    }
    WindowKeys { host:prefs; placement:placement; anchors.right:parent.right; anchors.rightMargin:26; y:14 }
    component Label: Ink { font.pixelSize:12; caps:true; color:prefs.printingFinish.section }
    component Rule: Rectangle { color:prefs.marksFinish.divider; height:1 }
    component Choice: PaperAction {
        required property bool chosen
        treatment:chosen ? PaperAction.BoldBox : PaperAction.Label
        size:15
    }
    Item {
        anchors.fill:parent
        enabled: !prefs.reading && !prefs.saving
        anchors.margins:cabinet.rim+17
        anchors.topMargin:90
        anchors.bottomMargin:cabinet.base+18
        Row {
            x:4; spacing:4
            Repeater {
                model:["Appearance","Startup","Providers"]
                AbstractButton {
                    id: tabKey
                    required property string modelData
                    readonly property bool chosen:prefs.section===modelData
                    text:modelData; objectName:"settings"+text
                    width:132; height:44; y:chosen ? 0 : 6
                    onClicked: {
                        prefs.section=text
                        if (text==="Providers") key.forceActiveFocus()
                    }
                    background: Rectangle {
                        radius:5; color:tabKey.chosen ? prefs.paperFinish.page : prefs.paperFinish.divider
                        border.color:tabKey.visualFocus ? prefs.printingFinish.focus : prefs.paperFinish.dividerEdge
                        Image { anchors.fill:parent; opacity: prefs.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode:Image.Tile }
                        Rectangle { x:5; y:2; width:parent.width-10; height:4; radius:2; color:tabKey.chosen ? prefs.printingFinish.alert : "#647d76" }
                    }
                    contentItem: Ink {
                        text:tabKey.text; font.pixelSize:16; font.bold:true; bottomPadding:6
                        color:tabKey.chosen ? prefs.printingFinish.chosen : prefs.printingFinish.secondary; horizontalAlignment:Text.AlignHCenter
                    }
                }
            }
        }
        Rectangle {
            anchors.fill:parent; anchors.topMargin:36; anchors.bottomMargin:-4
            radius:4; color:prefs.paperFinish.pageEdge; border.color:"#725134"
        }
        Rectangle {
            anchors.fill:parent; anchors.topMargin:36
            color:prefs.paperFinish.page; radius:4; border.color:prefs.paperFinish.pageRim
            Image { anchors.fill:parent; opacity: prefs.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode:Image.Tile }
            Rectangle { x:20; width:1; height:parent.height; color:"#66aa5035" }
            Rectangle { x:23; width:1; height:parent.height; color:"#44aa5035" }
            Item {
                id: page
                anchors.fill:parent; anchors.leftMargin:40; anchors.rightMargin:25; anchors.topMargin:22; anchors.bottomMargin:69
                Column {
                    visible:prefs.section==="Appearance"
                    width:parent.width; spacing:Math.max(6,Math.min(15,(parent.height-200)/5))
                    RowLayout {
                        width:parent.width
                        Label { text:"Cabinet finish" }
                        Item { Layout.fillWidth:true }
                        PaperAction {
                            text:checks.request>=0 ? "Reading…" : "Import…"
                            objectName:"importFinish"; enabled:!prefs.pending
                            treatment:PaperAction.Label; onClicked:picker.open()
                        }
                    }
                    FinishPicker {
                        id:swatches; current:prefs.finish; width:parent.width
                        onChosen: sample => prefs.choose(sample)
                    }
                    Label { text:"New folder color" }
                    StockPicker { width:parent.width; target:prefs }
                    Rule { width:parent.width }
                    Row {
                        spacing:12
                        Label { text:"Card spacing"; height:34 }
                        Choice { chosen:!prefs.compact; text:"Standard"; onClicked:prefs.compact=false }
                        Choice { chosen:prefs.compact; text:"Compact"; onClicked:prefs.compact=true }
                    }
                }
                Column {
                    visible:prefs.section==="Startup"
                    width:parent.width; spacing:16
                    Label { text:"Opening tab" }
                    Flow {
                        width:parent.width; spacing:4
                        Repeater {
                            model:prefs.labels
                            Choice {
                                required property string modelData
                                required property int index
                                chosen:prefs.tab===prefs.media[index]; text:modelData
                                onClicked:prefs.tab=prefs.media[index]
                            }
                        }
                    }
                    Rule { width:parent.width }
                    Label { text:"Sort by" }
                    Row {
                        spacing:8
                        Repeater {
                            model:["Recent","Title","Type"]
                            Choice {
                                required property string modelData
                                chosen:prefs.order===modelData; text:modelData
                                onClicked:prefs.order=modelData
                            }
                        }
                    }
                }
                Column {
                    visible:prefs.section==="Providers"
                    width:parent.width; spacing:16
                    RowLayout {
                        width:parent.width
                        Label { text:"TMDB API key" }
                        Item { Layout.fillWidth:true }
                        Ink {
                            text:prefs.removing ? "Remove on save" : prefs.drawer.tmdbConfigured ? "Saved" : "Not set"
                            font.bold:true; color:prefs.removing ? prefs.printingFinish.alert : prefs.printingFinish.positive
                        }
                    }
                    Ink {
                        width:parent.width; wrapMode:Text.Wrap
                        text:"Tracker needs a TMDB key to check TV episodes. The key stays on this computer."
                    }
                    PaperField {
                        id:key; objectName:"tmdbKey"; width:parent.width; height:36
                        enabled:!prefs.removing; echoMode:TextInput.Password
                        Keys.onEscapePressed: prefs.close()
                        placeholderText:prefs.drawer.tmdbConfigured ? "Paste a replacement key" : "Paste your TMDB API key"
                        onAccepted:if (prefs.hasKey) prefs.save()
                    }
                    PaperAction {
                        visible:prefs.drawer.tmdbConfigured && !prefs.retry
                        text:prefs.removing ? "Keep key" : "Remove key"; treatment:PaperAction.Label
                        onClicked:{ key.clear(); prefs.removing=!prefs.removing }
                    }
                }
            }
            Rectangle { anchors.bottom:parent.bottom; anchors.bottomMargin:60; height:2; width:parent.width; color:prefs.marksFinish.footer }
            Rectangle { anchors.bottom:parent.bottom; anchors.bottomMargin:56; height:1; width:parent.width; color:prefs.marksFinish.faint }
            RowLayout {
                anchors.bottom:parent.bottom; anchors.left:page.left; anchors.right:page.right; height:56
                PaperAction {
                    visible:!prefs.retry && prefs.section!=="Providers"
                    text:"Defaults"; treatment:PaperAction.Label
                    onClicked: {
                        if (prefs.section==="Appearance") { prefs.stock=0; prefs.compact=false; prefs.choose(Materials.builtin("classic")) }
                        else { prefs.tab=""; prefs.order="Recent" }
                    }
                }
                PaperAction {
                    visible:prefs.retry && prefs.batch; treatment:PaperAction.Label; text:"Skip series"
                    onClicked:{ prefs.close(); prefs.drawer.refreshVisible(true) }
                }
                PaperAction {
                    visible:prefs.stale; text:"Reload"; onClicked:prefs.resetDraft()
                }
                Ink {
                    id:error; visible:!prefs.finishError
                    color:prefs.printingFinish.alert; Layout.fillWidth:true; Layout.minimumWidth:0; wrapMode:Text.Wrap; font.pixelSize:13 }
                Ink {
                    visible:!!prefs.finishError; text:prefs.finishError; color:prefs.printingFinish.alert
                    Layout.fillWidth:true; Layout.minimumWidth:0; wrapMode:Text.Wrap; font.pixelSize:13
                }
                PaperAction { text:"Cancel"; treatment:PaperAction.Label; onClicked:prefs.close() }
                PaperAction {
                    objectName:"saveSettings"; treatment:PaperAction.Primary
                    text:prefs.retry ? "Save and refresh" : "Save"
                    enabled:prefs.canSave
                    onClicked:prefs.save()
                }
            }
        }
    }
}

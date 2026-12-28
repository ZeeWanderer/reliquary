pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import Reliquary.Desktop
import QtQuick.Controls.Basic
import QtQuick.Layouts

ApplicationWindow {
    id: win
    FinishPreview { id: checks }
    readonly property string storedFinish: options.finish
    readonly property var committed: Materials.builtin(storedFinish) ?? Materials.resolve(drawer.decodeFinish(storedFinish),checks)
    property var preview: null
    readonly property var finish: preview ?? (committed.error ? Materials.builtin("classic") : committed)
    readonly property string finishName: finish.name
    readonly property var stockFinish: finish?.stock ?? Materials.builtin("classic").stock
    readonly property var marksFinish: finish?.marks ?? Materials.builtin("classic").marks
    readonly property var metalFinish: finish?.metal ?? Materials.builtin("classic").metal
    readonly property var paperFinish: finish?.paper ?? Materials.builtin("classic").paper
    readonly property var printingFinish: finish?.printing ?? Materials.builtin("classic").printing
    required property var drawer
    required property bool demo
    required property var account
    minimumWidth: 990; minimumHeight: 650
    property bool rememberWindow: !demo
    WindowPlacement { id: windowPlacement }
    Component.onCompleted: windowPlacement.open(win, rememberWindow ? "cabinet" : "",
                                          WindowFit.opening(win, 1320, 842))
    title: demo ? "Tracker  •  Sample catalogue" : "Tracker"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    Shortcut { sequence: "F11"; onActivated: windowPlacement.toggleFullscreen() }
    Shortcut { sequences: [StandardKey.Quit]; onActivated: win.close() }
    font.family: "Lato"; font.pixelSize: 15
    palette.dark: win.paperFinish.stackEdge; palette.mid: win.paperFinish.stack; palette.light: win.paperFinish.front
    palette.highlight: "#306b65"
    palette.highlightedText: "#fffaf0"
    palette.window: win.paperFinish.sheet; palette.windowText: win.printingFinish.ink
    palette.base: win.paperFinish.cardTop; palette.text: win.printingFinish.ink; palette.button: win.paperFinish.tab
    palette.buttonText: win.printingFinish.menu; palette.placeholderText: win.printingFinish.placeholder

    background: null
    Cabinet {
        id: cabinet
        anchors.fill: parent
        host: win
        framed: windowPlacement.framed
        headerHeight: header.height
    }
    function compareLists() { comparison.get().open() }
    function clearSearch() { search.clear() }
    function restoreSearch(value) { search.text = value; debounce.stop() }
    readonly property var options: drawer.preferences
    readonly property Filing filing: Filing { id: files; ui: win; tray: tray }
    property QtObject activeMenu: null
    function deselect() {
        if (files.picking) files.cancel()
        else if (files.arranging) files.current.cancel()
        else if (files.current?.member) files.current.cover()
        else {
            files.clearCover()
            drawer.selectCard("")
        }
    }
    Shortcut {
        enabled: win.ready && !win.drawer.busy && !tray.archived && !win.showingDrafts
        sequence: "Ctrl+Shift+N"; onActivated: files.begin()
    }
    Shortcut {
        enabled: win.available && !win.closePending && !win.writing && !win.showingDrafts &&
                 !(files.locked && win.drawer.busy) && (files.locked || !!files.current || win.drawer.selected>=0)
        sequence: "Esc"; onActivated: win.deselect()
    }
    Shortcut {
        enabled: win.available && !win.drawer.busy && (files.picking ? files.canSave : files.arranging && files.current.validName)
        sequences: [StandardKey.Save]; onActivated: files.picking ? files.save() : files.current.save()
    }
    // A completed action can put a different card under the same button.
    // Allow deliberate repeated steps, but keep a double click on one target.
    property string lastTarget
    property point lastPoint
    Timer { id: clickInterval; interval: Qt.styleHints.mouseDoubleClickInterval }
    function acceptAction(key, target) {
        const point = key.mapToItem(contentItem,key.width/2,key.height/2)
        if (clickInterval.running && lastTarget !== target &&
            Math.abs(point.x-lastPoint.x)<5 && Math.abs(point.y-lastPoint.y)<5) return false
        lastTarget = target
        lastPoint = point
        clickInterval.restart()
        return true
    }
    readonly property bool writing: board.editing
    readonly property bool hasChanges: board.modified
    readonly property bool ready: available && !files.locked
    // A transient window can leave both QWindows active. Only the focused
    // surface owns shared Escape and Save shortcuts.
    readonly property bool available: !(prefs.item?.visible && prefs.item.active) && !activeMenu && !gitSheet.showing && !comparison.showing && !report.visible && !updateDialog.visible
    Binding { target: win.drawer; property: "suspended"; value: win.writing || !win.ready }
    readonly property bool showingDrafts: tray.draftsOnly
    readonly property string paperKey: board.key
    readonly property var drafts: drawer.drafts
    readonly property var draftKeys: {
        const keys = Array.from(drafts.keys)
        if (writing && paperKey) {
            const i = keys.indexOf(paperKey)
            if (hasChanges && i < 0) keys.unshift(paperKey)
            if (!hasChanges && i >= 0) keys.splice(i,1)
        }
        return keys
    }
    function protects(id) { return !!id && draftKeys.includes(id) }
    function inspectRow(row) {
        if (files.locked) return
        const folder = tray.folderAt(row)
        if (folder) { files.cover(folder); return }
        const target = tray.rowKey(row)
        if (!target) return
        files.clearCover()
        if (board.key !== target || !board.modified) {
            board.park()
            if (showingDrafts) board.showCard(target)
            else if (drawer.current.id === target) board.showCard()
            else drawer.selectCard(target) // selectionChanged loads the paper.
        } else if (!showingDrafts) drawer.selectCard(target)
    }
    function afterDraft() {
        if (showingDrafts) tray.afterDraft()
        else board.showCard()
    }
    function saveAll() { board.saveAll() }
    function updateDraft(key) { tray.updateDraft(key) }
    function refreshDrafts() { tray.listDrafts() }
    function prepareNavigation() { board.park() }
    function showSelection() { board.showCard() }
    function openDrafts() {
        board.remember()
        if (showingDrafts) tray.leaveArchive()
        else if (draftKeys.length) tray.openDrafts()
    }
    function edit(isNew) {
        if (drawer.busy || files.locked) return
        files.clearCover()
        if (isNew && showingDrafts) tray.leaveArchive()
        board.edit(isNew,tray.kind)
    }
    function prepareJob() {
        board.remember()
        if (writing && !hasChanges) board.cancel()
    }
    function activatedFromDesktop(directory, updated) {
        if (updated) info("Close and reopen Tracker to use the new version.")
        if (!ready || drawer.busy) {
            if (directory && directory !== drawer.path) info("Finish the current task before switching catalogues.")
            return
        }
        if (directory && directory !== drawer.path) drawer.openCatalogue(directory)
    }
    // Closing can wait for a catalogue change and then a separate, guarded
    // draft write. The event loop, including the close button, stays live.
    property bool closePending: false
    function keepEditing() {
        if (!closePending) return
        closePending = false
        toastTimer.stop()
    }
    Shortcut { sequence: "Esc"; enabled: win.closePending; onActivated: win.keepEditing() }
    function resumeClose(ok) {
        if (!ok) closePending = false
        else if (closePending) Qt.callLater(function() {
            if (win.closePending && !win.drawer.saving) win.close()
        })
    }
    Connections {
        target: win.drafts
        function onSettled(success) { win.resumeClose(success) }
        function onEdited() { win.keepEditing() }
    }
    onClosing: event => {
        if (gitSheet.item?.locked) {
            event.accepted = false
            info("Wait for the Git operation to finish.")
        } else {
            board.remember()
            closePending = true
            event.accepted = !drawer.saving && drafts.flush()
            if (event.accepted) {
                closePending = false
                if (prefs.item?.visible) prefs.item.close()
            } else if (closePending) info("Saving changes…  Esc to keep editing")
        }
    }
    function showReport(heading, text) {
        report.title = heading
        reportText.text = text
        report.open()
    }
    function info(message) {
        toastText.text = message
        toastTimer.restart()
    }
    readonly property var statuses: ["active","planned","on-hold","completed","dropped"]
    function stateName(code) {
        return ({"planned":"Planned","active":"Active","on-hold":"On hold","completed":"Completed","dropped":"Dropped"})[code] || ""
    }
    function tint(kind) {
        return ({"novel":win.marksFinish.novel,"anime":win.marksFinish.anime,"movie":win.marksFinish.movie,"series":win.marksFinish.series,"manga":win.marksFinish.manga})[kind] || win.marksFinish.other
    }

    Connections {
        target: win.drawer
        property bool switching: false
        function onWriteFinished(success) { win.resumeClose(success) }
        function onCatalogueChanging() {
            switching = true
            board.remember()
        }
        function onTmdbRequired(all) { prefs.get().start(true,all) }
        function onPathChanged() {
            win.account.cancel()
            // Keep searches and navigation entered while the initial read
            // was pending. Only switching catalogues resets the tray.
            if (switching) {
                search.clear()
                debounce.stop()
                tray.startup()
                switching = false
            } else if (!tray.kind && !tray.status && tray.order === "Recent") {
                tray.startup()
            }
            board.showCard()
        }
        function onNotice(message) { win.info(message) }
        function onResultsChanged() { if (!win.closePending) toastTimer.stop() }
        function onReport(message) { win.showReport("Catalogue report",message) }
        function onLocate(id) { search.clear(); debounce.stop(); tray.clearFilters() }
    }
    Shortcut { enabled: win.available && !files.arranging; sequences: [StandardKey.Find]; onActivated: { search.forceActiveFocus(); search.selectAll() } }
    Shortcut { enabled: win.ready && createKey.enabled; sequences: [StandardKey.New]; onActivated: win.edit(true) }
    Shortcut { enabled: win.ready && !win.drawer.busy; sequences: [StandardKey.Refresh]; onActivated: { win.prepareJob(); win.drawer.reload() } }
    Shortcut { enabled: win.ready && !win.drawer.busy; sequence: "Ctrl+,"; onActivated: prefs.get().start(false,false) }
    Shortcut { enabled: win.ready && win.draftKeys.length > 0 && !win.drawer.busy; sequence: "Ctrl+Shift+S"; onActivated: board.saveAll() }
    Shortcut { enabled: win.ready && win.writing; sequences: [StandardKey.Save]; onActivated: board.save() }
    Shortcut {
        enabled: win.ready && win.writing && !win.closePending && !win.drawer.busy; sequence: "Esc"
        onActivated: board.activeFocus ? board.cancel() : board.focusPaper()
    }

    Item {
        id: header
        objectName: "titleBar"
        width: parent.width; height: 78
        // Only bare header space can start a window gesture. A press
        // in the field belongs to text selection even after leaving it.
        Item {
            anchors.fill: parent
            containmentMask: QtObject {
                function contains(point: point): bool {
                    const hit = controls.childAt(point.x-controls.x,point.y-controls.y)
                    return hit !== search && hit !== draftsKey && hit !== createKey && hit !== menuKey && hit !== windowKeys
                }
            }
            TapHandler { onDoubleTapped: windowPlacement.toggleMaximized() }
            DragHandler {
                objectName: "headerDrag"
                target: null
                onActiveChanged: if (active) win.startSystemMove()
            }
        }
        RowLayout {
            id: controls
            anchors.fill: parent; anchors.leftMargin: cabinet.framed ? 31 : 20; anchors.rightMargin: cabinet.framed ? 31 : 14
            spacing: win.width > 1100 ? 14 : 9
            Image { source: "qrc:/tracker.svg"; sourceSize.width: 46; sourceSize.height: 46 }
            Ink {
                text: "Tracker"; serif: true; font.pixelSize: 37; font.bold: true; color: "#ffebc2"
                style: Text.Raised; styleColor: "#14211e"
            }
            Item { Layout.fillWidth: true }
            TextField {
                id: search
                enabled: !files.arranging
                objectName: "searchBox"
                Layout.preferredWidth: Math.min(486,win.width*0.35)
                Layout.fillWidth: true; Layout.maximumWidth: Layout.preferredWidth
                Layout.minimumWidth: 176; Layout.preferredHeight: 41
                leftPadding: 44; rightPadding: 42
                color: "#fffae9"; placeholderText: width < 330 ? "Search cards" : "Search titles, authors, links or IDs"
                placeholderTextColor: "#bac8bb"
                font.pixelSize: 16; selectByMouse: true
                onTextChanged: debounce.restart()
                Timer { id: debounce; interval: 110; onTriggered: tray.apply() }
                background: Rectangle {
                    radius: 7; color: win.metalFinish.search; border.color: search.activeFocus ? "#e6bc77" : win.metalFinish.searchEdge
                    Rectangle { x: 1; y: 1; width: parent.width-2; height: 4; color: "#35000000"; radius: 3 }
                }
                Item {
                    x: 16; y: 12; width: 18; height: 18
                    Rectangle { width: 14; height: 14; radius: 7; color: "transparent"; border.width: 2; border.color: "#dcc39a" }
                    Rectangle { x: 11; y: 14; rotation: 45; width: 8; height: 2; radius: 1; color: "#dcc39a" }
                }
                AbstractButton {
                    id: clearKey
                    objectName: "clearSearchButton"
                    anchors.right: parent.right
                    width: 36; height: parent.height
                    visible: search.length > 0
                    hoverEnabled: true
                    activeFocusOnTab: true
                    Accessible.name: "Clear search"
                    onClicked: { search.clear(); search.forceActiveFocus() }
                    Rectangle {
                        objectName: "clearHighlight"
                        anchors.centerIn: parent
                        width: 25; height: 25; radius: 5
                        color: clearKey.down ? "#38000000" : clearKey.hovered ? "#21ffffff" : "transparent"
                        border.width: clearKey.visualFocus ? 2 : 0
                        border.color: "#e6bc77"
                        CrossMark {
                            anchors.centerIn: parent
                            anchors.alignWhenCentered: false
                            width: 14; height: 14; ink: "#fff1cf"
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            CabinetKey {
                id: draftsKey; objectName: "draftsKey"
                enabled: !files.locked && (win.draftKeys.length > 0 || win.showingDrafts)
                text: "Drafts  "+win.draftKeys.length
                hint: win.showingDrafts ? "Back to catalogue" : "Show unfinished cards"
                marked: win.showingDrafts
                Layout.preferredWidth: 94; Layout.preferredHeight: 41
                onClicked: win.openDrafts()
            }
            CabinetKey {
                id: createKey; objectName: "newCardButton"; enabled: !win.drawer.busy && !files.locked
                text: "＋  New card"; hint: "New card   Ctrl+N"; size: 16
                Layout.preferredWidth: 132; Layout.preferredHeight: 41
                onClicked: win.edit(true)
            }
            CabinetKey {
                id: menuKey; objectName: "menuKey"; enabled: !files.locked
                hint: "Catalogue menu"
                Layout.preferredWidth: 42; Layout.preferredHeight: 41
                contentItem: Item {
                    Column {
                        objectName: "keyLegend"; anchors.centerIn: parent
                        spacing: 3
                        Repeater {
                            model: 3
                            Rectangle { width: 16; height: 2; radius: 1; color: "#fffaec" }
                        }
                    }
                }
                onClicked: commands.toggle()
                PaperMenu {
                    id: commands; objectName: "catalogueMenu"
                    x: menuKey.width-width; y: menuKey.height+6
                    PaperItem {
                        text: "New folder…"; objectName: "menuFolder"; shortcutText: "Ctrl+Shift+N"
                        visible: !tray.archived && !tray.draftsOnly; enabled: !win.drawer.busy
                        onTriggered: files.begin()
                    }
                    PaperDivider {}
                    PaperItem { text: "Refresh results…"; visible: !tray.archived && !tray.draftsOnly; enabled: !win.drawer.busy && !win.demo && win.drawer.count > 0; onTriggered: { win.prepareJob(); updateDialog.open() } }
                    PaperItem { text: "Save all drafts"; shortcutText: "Ctrl+Shift+S"; enabled: !win.drawer.busy && win.draftKeys.length > 0; onTriggered: board.saveAll() }
                    PaperItem { text: "Reload from disk"; shortcutText: "F5"; enabled: !win.drawer.busy; onTriggered: { win.prepareJob(); win.drawer.reload() } }
                    PaperDivider {}
                    PaperItem {
                        objectName: "catalogueGit"
                        text: win.demo ? "Catalogue location…" : "Catalogue & Git…"
                        enabled: !win.drawer.busy
                        onTriggered: {
                            if (win.demo) win.showReport("Catalogue location",win.drawer.path)
                            else { win.prepareJob(); gitSheet.get().start() }
                        }
                    }
                    PaperItem { text: tray.archived || tray.draftsOnly ? "Back to catalogue" : "Archived cards"; onTriggered: tray.archived || tray.draftsOnly ? tray.leaveArchive() : tray.openArchive() }
                    PaperDivider {}
                    PaperItem { text: "Settings…"; shortcutText: "Ctrl+,"; enabled: !win.drawer.busy; onTriggered: prefs.get().start(false,false) }
                }
            }
            Rectangle { implicitWidth: 1; implicitHeight: 34; color: win.metalFinish.seam }
            WindowKeys {
                id: windowKeys
                host: win
                placement: windowPlacement
            }
        }
    }

    RowLayout {
        anchors.fill: parent; anchors.margins: cabinet.rim + (win.width > 1100 ? 18 : 8)
        // Include the tab in the input bounds while preserving the sheet width.
        anchors.rightMargin: anchors.leftMargin - board.overhang
        anchors.topMargin: header.height + 19; anchors.bottomMargin: cabinet.base + 20
        spacing: win.width > 1100 ? 30 : 18
        Tray {
            id: tray
            ui: win; query: search.text; enabled: !files.arranging
            Layout.fillWidth: true; Layout.fillHeight: true
        }
        IndexCard {
            id: board; objectName: "clipboard"; ui: win
            Layout.preferredWidth: Math.max(392,win.width*0.362) + board.overhang; Layout.fillHeight: true
        }
    }

    PopupLoader { id: gitSheet; sourceComponent: GitSheet { drawer: win.drawer } }
    Loader {
        id: prefs; active: false
        sourceComponent: Preferences { drawer: win.drawer; host: win }
        function get() { active = true; return item }
    }
    PopupLoader { id: comparison; sourceComponent: Compare { ui: win } }
    PaperDialog {
        id: report
        width: 708; tabSpace: reportScroll.overhang
        onOpened: reportScroll.home()
        contentItem: ScrollPane {
            id: reportScroll; objectName: "reportScroll"
            frame: ScrollPane.Ledger; paperInset: 26; view: reportView
            implicitHeight: Math.min(360, Math.max(48,reportText.contentHeight+8))
            Flickable {
                id: reportView; anchors.fill: parent; clip: true; contentHeight: reportText.contentHeight+8
                boundsBehavior: Flickable.StopAtBounds; flickableDirection: Flickable.VerticalFlick
                TextEdit {
                    id: reportText; y: 4; width: parent.width; textFormat: TextEdit.PlainText
                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                    color: win.printingFinish.handwriting; font.family: "Liberation Mono"; font.pixelSize: 15
                }
            }
        }
    }
    // A notice must never intercept the next click or cover the footer actions.
    Rectangle {
        parent: Overlay.overlay; z: 100
        x: tray.mapToItem(parent,tray.width/2,0).x-width/2
        y: tray.mapToItem(parent,0,tray.height).y-height-68
        width: Math.min(tray.width-100,toastText.implicitWidth+30); height: toastText.implicitHeight+18
        visible: toastTimer.running || win.closePending; opacity: toastHover.hovered ? 0 : 1
        color: "#172f2c"; border.color: "#f5d7a1"; radius: 6
        Ink {
            id: toastText; objectName: "noticeText"; anchors.centerIn: parent; width: parent.width-30
            color: "#ffefc7"; font.bold: true; wrapMode: Text.Wrap
        }
        HoverHandler { id: toastHover }
        Timer { id: toastTimer; interval: 3600 }
    }
    PaperDialog {
        id: updateDialog
        width: 510; title: "Refresh matching cards?"
        onAccepted: win.drawer.refreshVisible()
        contentItem: ColumnLayout {
            spacing: 18
            Ink {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "Check release data for linked titles in these " + win.drawer.count +
                      " results. Tracker sends provider IDs to AniList or TMDB. Completed updates are saved as they arrive."
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                PaperAction { text: "Cancel"; treatment: PaperAction.Label; onClicked: updateDialog.reject() }
                PaperAction { text: "Refresh"; treatment: PaperAction.Primary; onClicked: updateDialog.accept() }
            }
        }
    }
}

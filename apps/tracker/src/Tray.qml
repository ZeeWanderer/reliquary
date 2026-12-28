pragma ComponentBehavior: Bound
import QtQuick
import QtQml.Models
import "Materials.js" as Materials
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: tray
    readonly property var marksFinish: Window.window?.marksFinish ?? Materials.builtin("classic").marks
    readonly property var metalFinish: Window.window?.metalFinish ?? Materials.builtin("classic").metal
    readonly property var paperFinish: Window.window?.paperFinish ?? Materials.builtin("classic").paper
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    required property var ui
    required property string query
    readonly property var drawer: ui.drawer
    readonly property var files: ui.filing
    readonly property bool picking: files.picking
    readonly property bool folded: files.books.length>0 && (files.browsing || picking)
    readonly property real offsetTop: catalogueScroll.offset
    function restoreOffset(n) { Qt.callLater(function() { list.forceLayout(); catalogueScroll.seek(n) }) }
    function source(row) { return folded ? drawer.sourceRow(row) : row }
    function folderAt(row) {
        const id = folded ? drawer.folderAt(row) : ""
        return id ? files.books.find(book => book.folderId===id) : null
    }
    function revealFolder(book) {
        Qt.callLater(function() {
            if (!book?.active || !book.listed) return
            list.forceLayout()
            list.positionViewAtIndex(book.trayRow,ListView.Contain)
            // Contain aligns a tall folder at its cover. Restore the film
            // after that final scroll when returning to a tab.
            if (book.member) list.itemAtIndex(book.trayRow)?.item?.revealSelection()
        })
    }
    function indexOf(id) {
        for (let i=0; i<count; ++i) if (rowKey(i)===id) return i
        return -1
    }
    function revealCard(id) {
        Qt.callLater(function() {
            const row = indexOf(id)
            if (row<0) return
            list.forceLayout()
            list.positionViewAtIndex(row,ListView.Contain)
        })
    }
    property string kind: ""
    property string status: ""
    property string order: "Recent"
    readonly property bool archived: status === "archive"
    readonly property bool draftsOnly: status === "drafts"
    ListModel { id: draftRows; dynamicRoles: true }
    readonly property int count: draftsOnly ? draftRows.count : folded ? drawer.trayCount : drawer.count
    function rowKey(row) {
        if (row < 0 || row >= count) return ""
        return draftsOnly ? draftRows.get(row).summary.id : drawer.rowId(source(row))
    }
    function draftIndex(key) {
        for (let i=0; i<draftRows.count; ++i)
            if (draftRows.get(i).summary.id === key) return i
        return -1
    }
    function draftRow(key) {
        const entry = ui.drafts.get(key)
        if (!entry.key) return null
        const f = entry.fields, base = entry.card
        const type = f.kind || base.kind
        if (kind && type !== kind) return null
        const term = query.trim().toLowerCase()
        if (term && ![entry.title,base.title,f.author,f.aliases,f.links,f.anilist,f.imdb,f.tmdb,key]
                .join(" ").toLowerCase().includes(term)) return null
        return {summary:{id:key,title:entry.title,kind:type,status:f.status || base.status,
            author:f.author ?? base.author,year:f.year ?? base.year,label:entry.partsEditor ? "Parts" : f.progress || "",
            creating:!!entry.creating}}
    }
    function updateDraft(key) {
        if (!draftsOnly) return
        const row = draftRow(key), at = draftIndex(key)
        if (at < 0) {
            if (row) draftRows.append(row)
        } else if (row) draftRows.set(at,row)
        else draftRows.remove(at)
    }
    function listDrafts() {
        draftRows.clear()
        for (const key of ui.drafts.keys) {
            const row = draftRow(key)
            if (row) draftRows.append(row)
        }
    }
    function openDrafts() {
        const selected = ui.paperKey
        returnTo = {query:query,kind:kind,status:status,order:order,id:drawer.current.id || "",
                    offset:catalogueScroll.offset,previous:returnTo}
        ui.restoreSearch("")
        kind = ""
        listDrafts()
        status = "drafts"
        const row = draftIndex(selected)
        if (row<0 && count) ui.inspectRow(0)
        list.positionViewAtIndex(Math.max(0,row),ListView.Contain)
    }
    function afterDraft() {
        const at = list.currentIndex
        if (!ui.drafts.keys.length) { leaveArchive(); return }
        listDrafts()
        if (count) ui.inspectRow(Math.max(0,Math.min(at,count-1)))
        else leaveArchive()
    }
    property var returnTo: null
    readonly property bool linkedKind: !archived && !draftsOnly && ["anime","manga","novel"].includes(kind)
    function apply(reapply = false) {
        catalogueScroll.stop()
        if (draftsOnly) {
            listDrafts()
            if (count && draftIndex(ui.paperKey)<0) ui.inspectRow(0)
        } else drawer.filter(query,status,kind,order,reapply)
        list.positionViewAtBeginning()
    }
    function clearFilters() { returnTo = null; kind = ""; status = ""; order = "Recent"; apply() }
    function openTab(value) {
        if (value!==kind && !draftsOnly && !picking) ui.prepareNavigation()
        kind = value
        if (!archived && !draftsOnly) status = ""
        apply()
        if (!draftsOnly && !picking) {
            if (!ui.writing) ui.showSelection()
            if (files.current) revealFolder(files.current)
            else if (drawer.selected>=0) revealCard(drawer.current.id)
        }
    }
    function openArchive() {
        returnTo = {query:query,kind:kind,status:status,order:order,id:drawer.current.id || "",offset:catalogueScroll.offset}
        ui.restoreSearch("")
        kind = ""
        status = "archive"
        apply()
    }
    function leaveArchive() {
        const saved = returnTo
        if (!saved) { clearFilters(); return }
        const leavingDrafts = draftsOnly
        if (leavingDrafts) ui.prepareNavigation()
        returnTo = saved.previous ?? null
        ui.restoreSearch(saved.query)
        kind = saved.kind
        status = saved.status
        order = saved.order
        apply()
        drawer.selectCard(saved.id)
        if (leavingDrafts) ui.showSelection()
        list.forceLayout()
        catalogueScroll.seek(saved.offset)
    }
    function toggleFilter(value) { status = status === value ? "" : value; apply() }
    function startup() {
        returnTo = null
        kind = ui.options.tab
        order = ui.options.order
        status = ""
        apply()
    }
    Component.onCompleted: startup()

    Rectangle {
        x: -2; y: 40; width: parent.width+6; height: parent.height-30
        radius: 13; color: "#65190901"
    }
    Rectangle {
        id: frame
        y: 33; width: parent.width; height: parent.height-y
        radius: 10; border.color: tray.metalFinish.railOutline; border.width: 2
        gradient: Gradient {
            GradientStop { position: 0; color: tray.metalFinish.railTop }
            GradientStop { position: 0.16; color: tray.metalFinish.rail }
            GradientStop { position: 0.9; color: tray.metalFinish.railBottom }
            GradientStop { position: 0.91; color: tray.metalFinish.railEdge }
            GradientStop { position: 0.99; color: tray.metalFinish.railShade }
            GradientStop { position: 1; color: tray.metalFinish.railFoot }
        }
        Image { anchors.fill: parent; source: "qrc:/materials/steel.png"; fillMode: Image.Tile }
    }
    Row {
        id: tabs
        readonly property int travel: 6
        x: 12; spacing: 3
        Repeater {
            model: ["","anime","series","movie","novel","manga"]
            delegate: AbstractButton {
                required property string modelData
                required property int index
                id: tab
                objectName: "tab"+modelData
                enabled: !tray.picking || modelData==="anime"
                readonly property bool picked: tray.kind === modelData
                readonly property real lift: 1 - y / tabs.travel
                readonly property int count: tray.draftsOnly ? tray.ui.drafts.keys.filter(key => {
                    const entry = tray.ui.drafts.get(key)
                    return !modelData || (entry.fields.kind || entry.card.kind) === modelData
                }).length : tray.archived ? tray.drawer.archivedCounts[modelData] || 0 :
                    index ? tray.drawer.kindCounts[modelData] || 0 : tray.drawer.total
                Accessible.name: text + ", " + count + " cards"
                Accessible.role: Accessible.PageTab
                Accessible.selected: picked
                y: picked ? 0 : tabs.travel
                Behavior on y { NumberAnimation { duration: 100; easing.type: Easing.OutQuad } }
                width: (tray.width-39)/6
                height: 40
                text: ["All media","Anime","Series","Movies","Novels","Manga"][index]
                onClicked: tray.openTab(modelData)
                background: Rectangle {
                    id: tabPaper
                    topLeftRadius: 7; topRightRadius: 7
                    color: Qt.tint(tab.hovered ? tray.paperFinish.tabHover : tray.paperFinish.tab, Qt.alpha(strip.color,tab.lift))
                    border.color: Qt.tint(tray.paperFinish.tabEdge,Qt.alpha(strip.border.color,tab.lift))
                    // Reveal continuous paper through the strip's top rule as the tab rises.
                    Rectangle {
                        parent: joins
                        x: tabs.x + tab.x - strip.x + tabPaper.border.width
                        width: tab.width - 2 * tabPaper.border.width
                        // The border can round up to a whole pixel at fractional scale.
                        height: strip.border.width + 1
                        color: strip.color; opacity: tab.lift
                    }
                    Rectangle {
                        y: 2; x: 5; width: parent.width-10; height: 4
                        color: tab.index ? tray.ui.tint(tab.modelData) : tray.marksFinish.all; radius: 2
                    }
                    Image { anchors.fill: parent; opacity: tray.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                }
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent; spacing: 5
                        Ink {
                            id: tabLabel
                            text: tab.text; font.bold: true
                            font.pixelSize: tray.width > 610 ? 15 : 13
                            color: tab.picked ? tray.printingFinish.pickedTab : tray.printingFinish.tab
                        }
                        Ink {
                            anchors.verticalCenter: tabLabel.verticalCenter
                            visible: tabLabel.implicitWidth + implicitWidth + 13 <= tab.width
                            text: tab.count; mono: true; font.pixelSize: tray.width > 610 ? 12 : 11
                            color: tab.picked ? tray.printingFinish.pickedCount : tray.printingFinish.count
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        id: strip; objectName: "filterStrip"
        y: 38; x: 9; width: parent.width-18; height: 51
        radius: 4; color: tray.paperFinish.filter; border.color: tray.paperFinish.filterEdge
        Item { id: joins; anchors.fill: parent }
        Image { anchors.fill: parent; opacity: tray.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
        RowLayout {
            anchors.fill: parent; anchors.margins: 8; spacing: 2
            Ink {
                visible: tray.archived || tray.draftsOnly; text: tray.draftsOnly ? "Drafts" : "Archived cards"; caps: true
                color: tray.printingFinish.alert; font.pixelSize: 13; leftPadding: 8
            }
            Repeater {
                model: tray.archived || tray.draftsOnly ? [] : [""].concat(tray.ui.statuses)
                delegate: AbstractButton {
                    id: stateKey
                    required property string modelData
                    property bool picked: tray.status === modelData
                    text: modelData ? tray.ui.stateName(modelData) : "All"
                    implicitWidth: stateText.implicitWidth+(tray.width > 655 ? 23 : 11); implicitHeight: 31
                    onClicked: { tray.status = modelData; tray.apply() }
                    background: Rectangle { radius: 4; color: stateKey.picked ? tray.marksFinish.selected : stateKey.hovered ? tray.marksFinish.filterHover : "transparent" }
                    contentItem: Ink {
                        id: stateText; font.bold: true; font.pixelSize: tray.width > 610 ? 14 : 12
                        text: stateKey.text; color: stateKey.picked ? tray.marksFinish.selectedText : tray.printingFinish.filter; horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
            Item { Layout.fillWidth: true }
            PaperAction {
                visible: tray.draftsOnly; text: "Save all"; objectName: "saveAll"
                enabled: !tray.drawer.busy && tray.ui.draftKeys.length > 0
                treatment: PaperAction.Primary; onClicked: tray.ui.saveAll()
            }
            PaperAction {
                visible: !tray.draftsOnly
                treatment: PaperAction.Label; text: tray.order + "  ▾"; hint: "Sort cards"; size: 13
                objectName: "sortKey"
                onClicked: sortMenu.toggle()
                PaperMenu {
                    id: sortMenu; y: parent.height
                    width: 158
                    Repeater {
                        model: ["Recent","Title","Type"]
                        PaperItem {
                            required property string modelData
                            text: modelData
                            marked: tray.order === modelData
                            onTriggered: { tray.order = modelData; tray.apply(true) }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        id: slot
        anchors { top: strip.bottom; left: parent.left; right: parent.right; bottom: foot.top; margins: 10; topMargin: 7; bottomMargin: 0 }
        color: tray.metalFinish.slot; radius: 5; border.color: tray.metalFinish.slotEdge
        ScrollPane {
            id: catalogueScroll
            objectName: "catalogueScroll"
            anchors.fill: parent; anchors.margins: 4
            view: list
            frame: ScrollPane.Tray
            Connections {
                target: tray.drawer
                function onResultsChanged() {
                    catalogueScroll.stop()
                    if (rowMenu.visible) rowMenu.close()
                }
            }
            ListView {
                id: list; anchors.fill: parent
                objectName: "catalogueList"
                pixelAligned: false; flickableDirection: Flickable.VerticalFlick
                clip: true; boundsBehavior: Flickable.StopAtBounds
                // Reuse the visible rows. An asynchronous cache request can
                // outlive its index when a search resets the model mid-scroll.
                reuseItems: true
                cacheBuffer: 0
                // Keep the chooser installed until the last cover has left
                // the view. Plain cards and drafts share the same delegate.
                delegate: tray.folded || model===tray.drawer.trayModel ? mixedDelegate : cardDelegate
                Component { id: cardDelegate; CardRow {} }
                model: tray.draftsOnly ? draftRows : tray.folded ? tray.drawer.trayModel : tray.drawer
                currentIndex: tray.picking ? -1 : tray.draftsOnly ? tray.draftIndex(tray.ui.paperKey) :
                    tray.folded ? (tray.files.current?.trayRow ?? tray.drawer.traySelection) : tray.drawer.selected
                DelegateChooser {
                    id: mixedDelegate
                    role: "isFolder"
                    DelegateChoice {
                        roleValue: true
                        delegate: Loader {
                            id: coverRow
                            required property string folderId
                            readonly property var book: tray.files.books.find(b => b.folderId===folderId) ?? null
                            width: list.width
                            active: !!book
                            sourceComponent: FolderPocket { book: coverRow.book; trayList: list }
                        }
                    }
                    DelegateChoice { delegate: cardDelegate }
                }
                keyNavigationEnabled: false
                function context(row, pos) {
                    if (row < 0 || tray.draftsOnly || tray.picking || tray.source(row)<0) return
                    catalogueScroll.stop()
                    tray.ui.inspectRow(row)
                    list.forceActiveFocus()
                    // Build link actions only on demand, for the row that was selected.
                    rowMenu.card = tray.drawer.current
                    rowMenu.popup(pos)
                }
                Keys.onDownPressed: { catalogueScroll.stop(); tray.ui.inspectRow(currentIndex+1) }
                Keys.onUpPressed: { catalogueScroll.stop(); tray.ui.inspectRow(currentIndex<0 ? tray.count-1 : currentIndex-1) }
                Keys.onPressed: event => {
                    if ((event.key === Qt.Key_Plus || event.key === Qt.Key_Minus) && !tray.drawer.busy && !tray.archived && !tray.draftsOnly) {
                        if (!event.isAutoRepeat && !tray.ui.protects(tray.drawer.current.id))
                            tray.drawer.step(tray.source(currentIndex),false,event.key === Qt.Key_Minus)
                        event.accepted = true
                    } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                        if (currentItem) context(currentIndex,currentItem.mapToItem(list,110,32))
                        event.accepted = true
                    }
                }
                PaperMenu {
                    id: rowMenu; objectName: "rowMenu"; parent: list; contextMenu: true
                    property var card: ({})
                    readonly property var targets: card.sites || []
                    readonly property bool unlocked: !tray.drawer.busy && !tray.ui.protects(card.id)
                    readonly property bool writable: !card.archived && unlocked
                    component LinkAction: PaperItem {
                        required property var modelData
                        readonly property string detail: modelData.season ? "S"+modelData.season : modelData.detail
                        symbol: "chain"; provider: modelData.provider || ""
                        text: modelData.name + (detail ? " · " + detail : "")
                        Accessible.name: modelData.name + (modelData.detail ? " · " + modelData.detail : "")
                    }
                    PaperItem {
                        text: rowMenu.card.kind === "movie" ? "Mark watched" : "Advance progress"
                        symbol: rowMenu.card.kind === "movie" ? "check" : "advance"
                        visible: !tray.archived
                        shortcutText: "+"; enabled: rowMenu.writable && !!rowMenu.card.canStep
                        onTriggered: tray.drawer.step(tray.drawer.selected,false)
                    }
                    PaperItem {
                        text: "Step back"; shortcutText: "−"; symbol: "back"
                        visible: !tray.archived && rowMenu.card.kind !== "movie"
                        enabled: rowMenu.writable && !!rowMenu.card.canRetreat
                        onTriggered: tray.drawer.step(tray.drawer.selected,false,true)
                    }
                    PaperItem {
                        objectName: "editRow"; symbol: "pencil"; visible: !tray.archived
                        text: "Edit card"; enabled: !tray.drawer.busy
                        onTriggered: tray.ui.edit(false)
                    }
                    PaperItem {
                        text: "New folder…"; objectName: "fromRow"; symbol: "book"
                        visible: !tray.archived && rowMenu.card.kind==="anime"
                        enabled: !tray.drawer.busy
                        onTriggered: tray.files.begin(rowMenu.card)
                    }
                    PaperMenu {
                        objectName: "rowStatus"; title: "Set status"; symbol: "status"; width: 177
                        nested: true; listed: !tray.archived; enabled: rowMenu.writable
                        Repeater {
                            model: tray.ui.statuses
                            PaperItem {
                                required property string modelData
                                text: tray.ui.stateName(modelData); marked: rowMenu.card.status===modelData
                                enabled: rowMenu.writable
                                onTriggered: tray.drawer.edit({status:modelData},false)
                            }
                        }
                    }
                    PaperDivider { visible: !tray.archived }
                    PaperItem {
                        text: rowMenu.targets.length===1 ? "Open " + rowMenu.targets[0].name : ""
                        symbol: "open"; provider: rowMenu.targets.length===1 ? rowMenu.targets[0].provider || "" : ""
                        visible: rowMenu.targets.length===1
                        onTriggered: tray.drawer.openLink(rowMenu.targets[0].url)
                    }
                    PaperMenu {
                        title: "Open link"; symbol: "open"
                        nested: true; listed: rowMenu.targets.length>1; width: 233
                        Repeater {
                            model: rowMenu.targets.length>1 ? rowMenu.targets : []
                            LinkAction { onTriggered: tray.drawer.openLink(modelData.url) }
                        }
                    }
                    PaperMenu {
                        id: copyMenu; title: "Copy"; symbol: "copy"; nested: true; width: 233
                        PaperItem { text: "Title"; symbol: "title"; onTriggered: tray.drawer.copy(rowMenu.card.title) }
                        PaperItem { text: "Progress"; symbol: "book"; onTriggered: tray.drawer.copy(rowMenu.card.label) }
                        MenuSeparator {
                            visible: rowMenu.targets.length>0
                            implicitHeight: visible ? 29 : 0; padding: 0; leftPadding: 42
                            contentItem: Ink {
                                text: "Link addresses"; caps: true; font.pixelSize: 10; color: tray.printingFinish.section
                            }
                            background: Rectangle { color: "#12724a1d" }
                        }
                        Instantiator {
                            onObjectAdded: (index,object) => copyMenu.insertItem(index+3,object)
                            onObjectRemoved: (index,object) => copyMenu.removeItem(object)
                            model: rowMenu.targets
                            delegate: LinkAction { onTriggered: tray.drawer.copy(modelData.url) }
                        }
                    }
                    PaperItem {
                        text: "Refresh releases"; enabled: rowMenu.writable && !tray.ui.demo
                        onTriggered: { tray.ui.prepareJob(); tray.drawer.refresh() }
                        symbol: "refresh"; visible: !tray.archived && !!rowMenu.card.canRefresh
                    }
                    PaperDivider {}
                    PaperItem {
                        text: rowMenu.card.archived ? "Restore card" : "Archive card"
                        symbol: rowMenu.card.archived ? "restore" : "archive"
                        enabled: rowMenu.unlocked
                        onTriggered: tray.drawer.edit({archived:!rowMenu.card.archived},false)
                    }
                }
                component CardRow: Item {
                    id: row
                    required property var summary
                    required property int index
                    readonly property bool draft: tray.ui.protects(summary.id)
                    readonly property bool picked: tray.picking ? tray.files.picked(summary.id) : tray.draftsOnly || (tray.ui.hasChanges && !list.activeFocus && !rowMenu.visible)
                        ? tray.ui.paperKey === summary.id : index === list.currentIndex
                    property color ink: tray.ui.tint(summary.kind)
                    width: list.width; height: tray.ui.options.compact ? 60 : tray.height > 645 ? 76 : 68

                    Rectangle {
                        anchors.fill: parent; anchors.bottomMargin: 2
                        topLeftRadius: 5; topRightRadius: 5
                        gradient: Gradient {
                            GradientStop { position: 0; color: row.picked ? tray.paperFinish.pickedTop : tray.paperFinish.cardTop }
                            GradientStop { position: 0.07; color: row.picked ? tray.paperFinish.picked : hit.containsMouse ? tray.paperFinish.cardHover : tray.paperFinish.card }
                            GradientStop { position: 0.94; color: row.picked ? tray.paperFinish.pickedFoot : hit.containsMouse ? tray.paperFinish.hoverFoot : tray.paperFinish.cardFoot }
                            GradientStop { position: 1; color: tray.paperFinish.cardEdge }
                        }
                        Image { anchors.fill: parent; opacity: tray.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                        Rectangle { x: 0; width: row.picked ? 8 : 4; height: parent.height; color: row.ink; topLeftRadius: 4 }
                        Rectangle { x: 81; width: 1; height: parent.height; color: tray.marksFinish.marginLeft }
                        Rectangle { x: 84; width: 1; height: parent.height; color: tray.marksFinish.marginRight }
                        Rectangle { x: 88; y: parent.height-9; width: parent.width-99; height: 1; color: tray.marksFinish.row }
                    }
                    MouseArea {
                        id: hit; objectName: "select-"+row.summary.id; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: mouse => {
                            if (tray.picking || (mouse.button===Qt.LeftButton && (mouse.modifiers & Qt.ControlModifier) &&
                                    !tray.draftsOnly && !tray.archived && row.summary.kind==="anime")) {
                                if (mouse.button===Qt.LeftButton) tray.files.fromRow(row.index,mouse.modifiers)
                                return
                            }
                            if (mouse.button === Qt.RightButton) { list.context(row.index,row.mapToItem(list,mouse.x,mouse.y)); return }
                            catalogueScroll.stop(); tray.ui.inspectRow(row.index); list.forceActiveFocus()
                        }
                        onDoubleClicked: mouse => {
                            if (!tray.picking && mouse.button === Qt.LeftButton && !row.summary.archived) {
                                tray.ui.inspectRow(row.index)
                                tray.ui.edit(false)
                            }
                        }
                    }
                    Rectangle {
                        x: 14; width: 58; height: 25; radius: 3
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -2
                        color: "transparent"; border.color: row.ink
                        rotation: (row.index % 3 - 1)*1.5
                        Ink {
                            anchors.centerIn: parent; caps: true; font.pixelSize: 10; font.letterSpacing: 0.9
                            text: row.summary.kind; color: row.ink
                        }
                    }
                    Column {
                        x: 99; width: progress.x-x-12; spacing: 4
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -3
                        Ink {
                            width: parent.width; text: row.summary.title; serif: true
                            font.pixelSize: tray.width > 625 ? 21 : 18; font.bold: true
                        }
                        Row {
                            width: parent.width; spacing: 7
                            Rectangle { y: 5; width: 7; height: width; radius: 4
                                color: tray.printingFinish[row.summary.status==="on-hold" ? "paused" : row.summary.status] ?? tray.printingFinish.planned }
                            Ink {
                                width: parent.width-16; font.pixelSize: 13; color: tray.printingFinish.author
                                text: (row.summary.creating ? "New   ·   " : "") + tray.ui.stateName(row.summary.status)
                                    + (row.summary.author ? "   ·   "+row.summary.author : row.summary.year ? "   ·   "+row.summary.year : "")
                                    + (row.summary.repeat ? "   ·   Repeat "+row.summary.repeat : "")
                                    + (row.summary.review || row.summary.duplicate ? "   ·   Review" : "")
                            }
                        }
                    }
                    Column {
                        id: progress
                        width: Math.min(126,tray.width*0.196); anchors.right: plus.left; anchors.rightMargin: 11
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -2
                        spacing: 3
                        Ink { width: parent.width; horizontalAlignment: Text.AlignRight; text: row.summary.label
                            color: tray.printingFinish.position; mono: true; font.pixelSize: tray.width > 605 ? 16 : 14; font.bold: true }
                        Ink { width: parent.width; visible: !!row.summary.available; horizontalAlignment: Text.AlignRight
                            font.pixelSize: 12; font.bold: !!row.summary.fresh; color: row.summary.fresh ? tray.printingFinish.alert : tray.printingFinish.latest
                            text: (row.summary.fresh ? "New  " : "Latest  ") + (row.summary.available || "") }
                    }
                    InkMark {
                        visible: row.draft && !tray.picking; symbol: "pencil"; width: 21
                        anchors.centerIn: plus
                        Accessible.name: "Unfinished draft"
                    }
                    PaperCheck {
                        visible: tray.picking
                        anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                        checked: row.picked; Accessible.name: "Include "+row.summary.title
                        onClicked: tray.files.fromRow(row.index,0)
                    }
                    StepKey {
                        id: plus; objectName: "rowStep"; width: visible || tray.picking ? 32 : 0; height: 32
                        compact: true
                        visible: !tray.archived && !tray.picking; opacity: row.draft ? 0 : enabled && forward ? 1 : 0.45
                        ui: tray.ui; card: row.summary; rowIndex: tray.source(row.index)
                        anchors.right: parent.right; anchors.rightMargin: 13; anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: -2
                    }
                }
            }
        }
        Rectangle {
            id: emptyNotice
            visible: !tray.count
            anchors.centerIn: parent; anchors.horizontalCenterOffset: -14
            width: Math.min(parent.width-62,372); height: message.height+46
            radius: 3; color: tray.paperFinish.notice; border.color: "#b69d75"
            Image { anchors.fill: parent; anchors.margins: 1; opacity: tray.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
            Rectangle { x: 1; y: 12; width: parent.width-2; height: 1; color: tray.marksFinish.rule }
            Column {
                id: message; anchors.centerIn: parent; spacing: 14
                Ink {
                    anchors.horizontalCenter: parent.horizontalCenter; font.pixelSize: 23; serif: true
                    text: tray.picking ? "No matching loose cards" : tray.drawer.loading ? "Reading catalogue…" :
                          tray.draftsOnly ? "No matching drafts" :
                          tray.archived ? (tray.query || tray.kind ? "No matching archived cards" : "No archived cards") :
                          tray.drawer.total ? "No matching cards" : "Your first card"
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter; spacing: 12
                    PaperAction {
                        text: "Clear filters"
                        visible: tray.picking ? !!tray.query || !!tray.status : !!tray.query || !!tray.kind || (!!tray.status && !tray.archived && !tray.draftsOnly)
                        onClicked: { tray.ui.restoreSearch(""); tray.openTab(tray.picking?"anime":"") }
                    }
                    PaperAction {
                        visible: !tray.picking && !tray.archived && !tray.draftsOnly && !tray.drawer.busy
                        text: "＋  New card"; treatment: PaperAction.Primary; onClicked: tray.ui.edit(true)
                    }
                }
            }
        }
    }

    Item {
        id: foot; height: 51; anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 15
            Rectangle {
                Layout.preferredWidth: 146; Layout.preferredHeight: 29; radius: 3
                color: "#e5c382"; border.color: "#19261f"
                Rectangle {
                    anchors.fill: parent; anchors.margins: 4; color: tray.paperFinish.counter; border.color: "#826138"
                    Ink { anchors.centerIn: parent; mono: true; font.bold: true; font.pixelSize: 13
                        text: tray.draftsOnly ? tray.count + " DRAFTS" : tray.picking ? tray.files.count+" SELECTED" : tray.drawer.count + (tray.status === "archive" ? " ARCHIVED" : " / " + tray.drawer.total + " CARDS") }
                }
            }
            Item { Layout.fillWidth: true }
            Ink { visible: tray.picking; color: "#fff1cb"; text: "Search keeps your selection"; font.pixelSize: 13 }
            Ink {
                visible: tray.drawer.busy && !(tray.drawer.loading && emptyNotice.visible && !tray.picking)
                text: tray.drawer.activity; color: "#fff4ce"; font.bold: true
            }
            CabinetKey { visible: tray.drawer.refreshing; text: "Stop"; onClicked: tray.drawer.stopRefresh() }
            CabinetKey {
                visible: !tray.picking && !tray.drawer.busy && tray.linkedKind
                text: "Compare AniList…"; size: 13; legend: true
                enabled: !tray.drawer.busy && !tray.ui.demo
                onClicked: tray.ui.compareLists()
            }
            CabinetKey {
                visible: !tray.drawer.busy && tray.linkedKind && (tray.drawer.reviews > 0 || tray.status === "review")
                text: "Review  " + tray.drawer.reviews; size: 13; legend: true; marked: tray.status === "review"
                hint: "Check grouped releases and shared IDs"
                onClicked: tray.toggleFilter("review")
            }
            CabinetKey {
                visible: !tray.picking && !tray.drawer.busy
                text: tray.archived || tray.draftsOnly ? "Back to catalogue" : "New releases"
                size: 13; legend: true; marked: tray.status === "new"
                onClicked: tray.archived || tray.draftsOnly ? tray.leaveArchive() : tray.toggleFilter("new")
            }
        }
    }
}

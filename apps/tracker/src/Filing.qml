pragma ComponentBehavior: Bound
import QtQuick
import "Stocks.js" as Stocks

QtObject {
    id: filing
    required property var ui
    required property var tray
    readonly property var drawer: ui.drawer
    readonly property string cardId: drawer.current.id || ""
    readonly property Component factory: Component { FolderState { manager: filing } }
    property var books: []
    property var covers: ({})
    property bool picking: false
    property var revising: null
    property var chosen: []
    property string anchor
    property string name
    property int stock
    property var before
    readonly property int count: chosen.length
    readonly property bool canSave: !drawer.busy && name.trim().length > 0 && count >= 2
    readonly property bool browsing: !picking && !tray.archived && !tray.draftsOnly && (!tray.kind || tray.kind==="anime")
    readonly property var current: browsing ? books.find(b => b.active && b.listed) ?? null : null
    readonly property bool arranging: !!current?.arranging
    readonly property bool locked: picking || arranging
    readonly property bool showing: picking || (!!current && !current.member && !ui.writing)
    readonly property bool hasFolders: browsing && books.some(b => b.listed)
    function load() {
        const old = books
        const next = drawer.folders.map(record => {
            const book = old.find(b => b.folderId===record.id)
            if (!book) return factory.createObject(filing,{record})
            book.record = record
            return book
        })
        if (old.length!==next.length || next.some((book,i) => old[i]!==book)) books = next
        for (const book of old) if (!next.includes(book)) book.destroy()
    }
    function updateCards() {
        for (const book of books) book.readCards()
    }
    property Connections watcher: Connections {
        target: filing.drawer
        function onFoldersChanged() { filing.load() }
        function onFolderSaved(id,removed) {
            const book = filing.books.find(item => item.folderId === id)
            if (filing.picking) filing.saved(book,removed)
            else if (book?.arranging) book.cancel()
        }
        function onSelectionChanged() {
            if (filing.browsing && filing.drawer.selected>=0) filing.clearCover()
        }
        function onDataChanged() { filing.updateCards() }
        function onResultsChanged() { filing.updateCards() }
        function onPathChanged() { filing.covers = ({}) }
    }
    Component.onCompleted: load()
    function clearCover() {
        if (covers[tray.kind]) covers = Object.assign({},covers,{[tray.kind]:""})
    }
    function cover(book) {
        ui.prepareNavigation()
        drawer.selectCard("")
        covers = Object.assign({},covers,{[tray.kind]:book.folderId})
    }
    function inspect(book,id) {
        if (!id || book.cards[id]?.unavailable) return
        ui.prepareNavigation()
        clearCover()
        if (!book.cards[id].shown) {
            ui.restoreSearch("")
            tray.status = ""
            tray.apply()
        }
        drawer.selectCard(id)
        ui.showSelection()
    }
    function begin(seed = null, edit = null) {
        if (locked || drawer.busy || tray.archived || tray.draftsOnly) return
        before = {term:tray.query, status:tray.status, kind:tray.kind, order:tray.order,
                  id:drawer.current.id || "", scroll:tray.offsetTop}
        ui.prepareNavigation()
        revising = edit
        name = edit?.title || ""
        stock = edit?.stock ?? Stocks.index(ui.options.stock)
        anchor = seed?.id || ""
        chosen = edit ? edit.orders[0].ids.map(id => edit.cards[id]) : seed ? [seed] : []
        picking = true
        drawer.pickingFolder(edit?.folderId || "")
        if (edit) ui.restoreSearch("")
        tray.kind = "anime"
        if (!seed) tray.status = ""
        tray.apply()
        if (seed) tray.revealCard(seed.id)
    }
    function picked(id) { return chosen.some(card => card.id===id) }
    function fromRow(row,modifiers) {
        if (drawer.busy) return
        const id = tray.rowKey(row)
        if (!id) return
        if (!picking) {
            begin(drawer.member(id))
            return
        }
        const from = anchor ? tray.indexOf(anchor) : -1
        const result = chosen.slice()
        if ((modifiers & Qt.ShiftModifier) && from>=0) {
            const step = from<=row ? 1 : -1
            for (let i=from; i!==row+step; i+=step) {
                const key = tray.rowKey(i)
                if (!picked(key)) result.push(drawer.member(key))
            }
        } else if (picked(id)) {
            remove(id)
            return
        } else {
            result.push(drawer.member(id))
            anchor = id
        }
        chosen = result
    }
    function remove(id) {
        chosen = chosen.filter(card => card.id!==id)
        if (anchor===id) anchor = chosen[chosen.length-1]?.id || ""
    }
    function move(i,d) {
        const next = chosen.slice()
        if (i+d<0 || i+d>=next.length) return
        next.splice(i+d,0,next.splice(i,1)[0])
        chosen = next
    }
    function finish() {
        picking = false
        revising = null
        chosen = []
        drawer.pickingFolder("")
    }
    function cancel() {
        if (!picking || drawer.busy) return
        finish()
        ui.restoreSearch(before.term)
        tray.kind = before.kind
        tray.status = before.status
        tray.order = before.order
        tray.apply()
        drawer.selectCard(before.id)
        ui.showSelection()
        tray.restoreOffset(before.scroll)
    }
    function save() {
        if (!canSave) return
        const ids = chosen.map(card => card.id)
        const orders = [{name:"Release",ids}]
        if (revising) {
            for (const order of revising.orders.slice(1)) {
                const retained = order.ids.filter(id => ids.includes(id))
                orders.push({name:order.name, ids:retained.concat(ids.filter(id => !retained.includes(id)))})
            }
        }
        drawer.saveFolder({id:revising?.folderId || "", title:name.trim(), stock:Stocks.paper[stock].name,
                           orders, order:revising?.order ?? 0})
    }
    function dissolve() {
        if (revising) drawer.saveFolder(revising.record,true)
    }
    function saved(book,removed) {
        finish()
        if (removed) {
            clearCover()
            drawer.selectCard("")
        } else {
            ui.restoreSearch("")
            tray.status = ""
            tray.kind = "anime"
            tray.apply()
            cover(book)
        }
        tray.restoreOffset(0)
    }
}

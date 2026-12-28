pragma ComponentBehavior: Bound
import QtQuick
import "Stocks.js" as Stocks

QtObject {
    id: book
    required property var manager
    required property var record
    readonly property var drawer: manager.drawer
    readonly property string folderId: record.id
    readonly property string title: record.title
    readonly property int stock: Stocks.index(record.stock)
    readonly property var orders: record.orders
    readonly property int order: record.order
    readonly property var ids: orders[order].ids
    readonly property int size: ids.length
    property var cards: ({})
    function readCards() {
        const rows = {}
        for (const key of ids) rows[key] = drawer.member(key)
        cards = rows
    }
    onIdsChanged: if (manager && ids) readCards()
    Component.onCompleted: readCards()
    readonly property var watched: ids.filter(key => cards[key]?.status==="completed")
    readonly property int done: watched.length
    readonly property string next: ids.find(key => !cards[key]?.unavailable && !watched.includes(key)) || ""
    readonly property string member: ids.includes(manager.cardId) && !cards[manager.cardId]?.unavailable ? manager.cardId : ""
    readonly property bool active: !!member || (!manager.cardId && manager.covers[manager.tray.kind]===folderId)
    readonly property string term: manager.tray.query.trim().toLowerCase()
    readonly property var matches: ids.filter(key => cards[key]?.shown && !cards[key]?.unavailable)
    readonly property int trayRow: drawer.folderRows[folderId] ?? -1
    readonly property bool listed: manager.browsing && trayRow>=0
    property bool arranging: false
    property var draft: []
    property string name
    property int editing: -1
    readonly property bool validName: name.trim().length>0 &&
        !orders.some((o,i) => i!==editing && o.name.toLowerCase()===name.trim().toLowerCase())
    function update(changes) { return !!drawer.saveFolder(Object.assign({},record,changes)) }
    function cover() { manager.cover(book) }
    function inspect(key) { manager.inspect(book,key) }
    function toggle(key) {
        if (manager.ui.protects(key)) return
        drawer.markComplete(key,!watched.includes(key))
    }
    function arrange(edit) {
        editing = edit ? order : -1
        name = edit ? orders[order].name : orders.length===1 ? "Story" : "My order"
        draft = ids.slice()
        arranging = true
    }
    function move(i,d) {
        if (i+d<0 || i+d>=size) return
        const rows = draft.slice()
        rows.splice(i+d,0,rows.splice(i,1)[0])
        draft = rows
    }
    function cancel() { arranging = false; draft = [] }
    function save() {
        if (!validName) return
        const nextOrders = orders.slice()
        const at = editing<0 ? nextOrders.length : editing
        nextOrders[at] = {name:name.trim(), ids:draft.slice()}
        update({orders:nextOrders,order:at})
    }
    function dropOrder() {
        if (editing>0) update({orders:orders.filter((o,i) => i!==editing),order:0})
    }
}

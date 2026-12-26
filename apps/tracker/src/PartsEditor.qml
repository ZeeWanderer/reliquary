pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: editor
    required property var ui
    required property int paperInset
    readonly property int endMargin: 14 + partsScroll.overhang
    readonly property var drawer: ui.drawer
    required property var card
    signal edited()
    property bool opened: false
    property bool partsChanged: false
    readonly property bool modified: opened && (partsChanged || track.checked !== !!card.trackParts)
    visible: opened
    spacing: 9
    ListModel {
        id: parts; dynamicRoles: true
        function checkChanges() {
            if (!editor.opened) return
            editor.edited()
            const original = editor.card.parts || []
            editor.partsChanged = count !== original.length || original.some((saved,i) => {
                const part = get(i)
                return part.id !== saved.id || part.role !== saved.role ||
                       part.total !== saved.total || part.watched !== saved.watched
            })
        }
        onDataChanged: checkChanges()
        onCountChanged: checkChanges()
        onRowsMoved: checkChanges()
    }
    function populate(items) {
        parts.clear()
        for (let item of items) parts.append(JSON.parse(JSON.stringify(item)))
    }
    function start(entry = null) {
        populate(entry ? entry.fields.parts : card.parts || [])
        partsChanged = false
        track.checked = entry ? entry.fields.trackParts : !!card.trackParts
        opened = true
        if (entry) parts.checkChanges()
        releases.positionViewAtBeginning()
    }
    readonly property real offset: partsScroll.offset
    onOffsetChanged: if (opened) edited()
    function seek(value) { releases.forceLayout(); partsScroll.seek(value) }
    function snapshot() { return {partsEditor:true,fields:{parts:values(),trackParts:track.checked}} }
    function close() { opened = false }
    function values() {
        const result = []
        for (let i=0; i<parts.count; i++) result.push(JSON.parse(JSON.stringify(parts.get(i))))
        return result
    }
    function save() {
        return drawer.saveDraft(card.id,card.revision,snapshot().fields)
    }
    Ink { Layout.rightMargin: editor.endMargin; Layout.fillWidth: true; text: editor.card.title || ""; serif: true; font.bold: true; font.pixelSize: 22 }
    Ink {
        Layout.rightMargin: editor.endMargin; Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13
        text: editor.card.duplicate ? "Another card shares an AniList ID. Check the mapping before saving." :
              "A cour continues a season. Extras are tracked separately. Use 0 for an unknown length."
    }
    ScrollPane {
        id: partsScroll; objectName: "partsScroll"
        frame: ScrollPane.Ledger; paperInset: editor.paperInset
        view: releases
        Layout.fillHeight: true; Layout.fillWidth: true
        ListView {
            id: releases; model: parts; clip: true
            anchors.fill: parent; pixelAligned: false; boundsBehavior: Flickable.StopAtBounds
            delegate: Column {
                id: row
                required property int index
                required property var model
                width: releases.width; height: 115; spacing: 4
                Rectangle { color: row.index ? "#70909b97" : "transparent"; width: parent.width; height: 1 }
                RowLayout {
                    width: parent.width; spacing: 3
                    PaperAction {
                        treatment: PaperAction.Label; size: 14; Layout.fillWidth: true; Layout.preferredWidth: 100
                        text: "↗  "+(row.model.name || "AniList · "+(row.index+1))
                        enabled: /^[1-9][0-9]*$/.test(row.model.id)
                        hint: text+(row.model.providerTotal ? " · "+row.model.providerTotal+" episodes" : "")
                        onClicked: editor.drawer.openLink("https://anilist.co/anime/"+row.model.id)
                    }
                    PaperAction { text: "↑"; treatment: PaperAction.Label; hint: "Move up"; enabled: row.index > 0; onClicked: parts.move(row.index,row.index-1,1) }
                    PaperAction { text: "↓"; treatment: PaperAction.Label; hint: "Move down"; enabled: row.index < parts.count-1; onClicked: parts.move(row.index,row.index+1,1) }
                    PaperAction { text: "×"; treatment: PaperAction.Label; hint: "Remove from draft"; onClicked: parts.remove(row.index) }
                }
                RowLayout {
                    width: parent.width; spacing: 9
                    Column {
                        Layout.fillWidth: true; Layout.preferredWidth: 80; spacing: 6
                        Ink { caps: true; text: "AniList" }
                        PaperField {
                            width: parent.width; text: row.model.id || ""; placeholderText: "Link or ID"
                            onTextEdited: {
                                const id = editor.drawer.aniListId(text,"anime") || text.trim()
                                if (id !== row.model.id)
                                    parts.set(row.index,{id:id,role:row.model.role,total:0,watched:row.model.watched,
                                                         name:"",format:"",released:0,providerTotal:0})
                            }
                        }
                    }
                    Column {
                        Layout.preferredWidth: 82; spacing: 4
                        Ink { caps: true; text: "Role" }
                        PaperAction {
                            treatment: PaperAction.Label; size: 14; height: 26; width: parent.width
                            text: row.model.role+" ▾"; onClicked: roles.toggle()
                            PaperMenu {
                                id: roles; width: 145; y: parent.height
                                Repeater {
                                    model: ["season","cour","extra"]
                                    PaperItem {
                                        required property string modelData
                                        text: modelData; marked: row.model.role===modelData
                                        onTriggered: parts.setProperty(row.index,"role",modelData)
                                    }
                                }
                            }
                        }
                    }
                    Column {
                        Layout.preferredWidth: 56; spacing: 6
                        Ink { caps: true; text: "Length"; font.pixelSize: 10 }
                        PaperField { width: parent.width; text: row.model.total; validator: IntValidator { bottom: 0; top: 9999 }
                            onTextEdited: parts.setProperty(row.index,"total",Number(text)) }
                    }
                    Column {
                        Layout.preferredWidth: 65; spacing: 6
                        Ink { caps: true; text: "Watched"; font.pixelSize: 10 }
                        PaperField { width: parent.width; text: row.model.watched; validator: IntValidator { bottom: 0; top: 9999 }
                            onTextEdited: parts.setProperty(row.index,"watched",Number(text)) }
                    }
                }
            }
        }
    }
    RowLayout {
        Layout.rightMargin: editor.endMargin
        PaperAction { text: "+  Release"; onClicked: { parts.append({id:"",role:"season",total:0,watched:0}); releases.positionViewAtEnd() } }
        Item { Layout.fillWidth: true }
        PaperAction {
            visible: !!editor.card.progress && !editor.card.trackParts; size: 13
            text: "Map " + (editor.card.progress || "") + " into draft"
            onClicked: {
                let items = editor.drawer.project(editor.values(),editor.card.progress)
                if (items.length) { editor.populate(items); track.checked = true }
            }
        }
    }
    PaperCheck {
        Layout.rightMargin: editor.endMargin; id: track; text: "Use watched counts for progress"
        onCheckedChanged: if (editor.opened) editor.edited()
    }
}

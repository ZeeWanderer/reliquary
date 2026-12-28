pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Layouts

ColumnLayout {
    id: editor
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    required property var ui
    required property int paperInset
    readonly property int endMargin: 14 + partsScroll.overhang
    readonly property var drawer: ui.drawer
    required property var card
    signal edited()
    property bool opened: false
    property bool partsChanged: false
    property var preview: ({})
    readonly property bool modified: opened && (partsChanged || track.checked !== !!card.trackParts)
    visible: opened
    enabled: !drawer.busy
    spacing: 7
    function updatePreview() {
        if (opened) preview = drawer.previewParts(card,snapshot().fields)
    }
    function changeLabel(before,after) {
        if (before && before !== after) return before+" → "+(after || "—")
        return after || "—"
    }
    ListModel {
        id: parts; dynamicRoles: true
        function checkChanges() {
            if (!editor.opened) return
            editor.edited()
            Qt.callLater(editor.updatePreview)
            const original = editor.card.parts || []
            editor.partsChanged = count !== original.length || original.some((saved,i) => {
                const part = get(i)
                return part.id !== saved.id || part.role !== saved.role ||
                       part.total !== saved.total || (track.checked && part.watched !== saved.watched)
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
        updatePreview()
        releases.positionViewAtBeginning()
    }
    readonly property real offset: partsScroll.offset
    onOffsetChanged: if (opened) edited()
    function seek(value) { releases.forceLayout(); partsScroll.seek(value) }
    function snapshot() { return {partsEditor:true,fields:{parts:values(),trackParts:track.checked,partsReviewed:true}} }
    function close() { opened = false }
    function values() {
        const result = []
        const original = !track.checked ?
            new Map((card.parts || []).map(p => [p.id,p.watched])) : null
        for (let i=0; i<parts.count; i++) {
            const part = JSON.parse(JSON.stringify(parts.get(i)))
            if (original) part.watched = original.get(part.id) || 0
            if (part.released === -1) delete part.released
            result.push(part)
        }
        return result
    }
    function save() {
        return drawer.saveDraft(card.id,card.revision,snapshot().fields)
    }
    Ink { Layout.rightMargin: editor.endMargin; Layout.fillWidth: true; text: editor.card.title || ""; serif: true; font.bold: true; font.pixelSize: 22 }
    Ink {
        objectName: "partsSummary"
        Layout.rightMargin: editor.endMargin; Layout.fillWidth: true; wrapMode: Text.Wrap
        font.pixelSize: 14; font.bold: true; color: editor.preview.error ? editor.printingFinish.alert : editor.printingFinish.handwriting
        text: editor.preview.error || "Progress  "+editor.changeLabel(editor.card.position,editor.preview.position)
            +"      Latest  "+editor.changeLabel(editor.card.available,editor.preview.latest)
    }
    Ink {
        Layout.rightMargin: editor.endMargin; Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13
        color: editor.card.duplicate ? editor.printingFinish.alert : editor.printingFinish.annotation
        text: editor.card.duplicate ? "Another card shares an AniList ID. Check the mapping before saving." :
              "A cour continues a season. Extras stay separate. Length 0 means unknown."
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
                width: releases.width; height: 137; spacing: 3
                Rectangle { color: row.index ? "#70909b97" : "transparent"; width: parent.width; height: 1 }
                RowLayout {
                    width: parent.width; spacing: 3
                    PaperAction {
                        treatment: PaperAction.Label; size: 15; Layout.minimumWidth: 0
                        text: "↗  "+(row.model.name || "AniList · "+(row.index+1))
                        enabled: /^[1-9][0-9]*$/.test(row.model.id)
                        hint: text+(row.model.providerTotal ? " · "+row.model.providerTotal+" episodes" : "")
                        onClicked: editor.drawer.openLink("https://anilist.co/anime/"+row.model.id)
                    }
                    Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
                    PaperAction { text: "↑"; treatment: PaperAction.Label; hint: "Move up"; enabled: row.index > 0; onClicked: parts.move(row.index,row.index-1,1) }
                    PaperAction { text: "↓"; treatment: PaperAction.Label; hint: "Move down"; enabled: row.index < parts.count-1; onClicked: parts.move(row.index,row.index+1,1) }
                    PaperAction { text: "×"; treatment: PaperAction.Label; hint: "Remove from draft"; onClicked: parts.remove(row.index) }
                }
                Ink {
                    width: parent.width; height: 18; font.pixelSize: 13; font.bold: true
                    text: editor.preview.labels?.[row.index] || ""
                    color: row.model.providerTotal && row.model.providerTotal!==row.model.total ? editor.printingFinish.alert : editor.printingFinish.annotation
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
                                if (id === row.model.id) return
                                const saved = (editor.card.parts || []).find(p => p.id === id)
                                parts.set(row.index,Object.assign({id:id,role:row.model.role,total:0,watched:0,
                                          name:"",format:"",released:-1,providerTotal:0},saved || {}))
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
                        visible: track.checked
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
        PaperCheck {
            id: track; objectName: "usePartCounts"; font.pixelSize: 13
            readonly property bool mapSaved: !editor.card.trackParts && !!editor.card.progress
            text: mapSaved && !checked ? "Map "+editor.card.progress+" to counts" : "Use watched counts"
            nextCheckState: function() {
                if (checked) return Qt.Unchecked
                if (mapSaved) {
                    const items = editor.drawer.project(editor.values(),editor.card.progress)
                    if (!items.length) return Qt.Unchecked
                    editor.populate(items)
                    parts.checkChanges()
                }
                return Qt.Checked
            }
            onCheckedChanged: if (editor.opened) parts.checkChanges()
        }
    }
}

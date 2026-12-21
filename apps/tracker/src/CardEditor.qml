pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The displayed card and the draft share the same sheet and text controls.
Column {
    id: form
    required property var paper
    readonly property var ui: paper.ui
    readonly property var drawer: paper.drawer
    readonly property var card: creating ? ({}) : paper.card
    property bool editing: false
    property bool creating: false
    property bool editingLinks: false
    property string kind
    property string status
    readonly property bool movie: kind === "movie"
    readonly property bool episode: kind === "anime" || kind === "series"
    readonly property bool grouped: !!card.trackParts || (card.parts || []).length > 1
    readonly property bool writable: !drawer.busy && (creating || (paper.hasCard && !card.archived))
    spacing: 14

    function load() {
        kind = card.kind || "novel"
        status = card.status || "planned"
        name.text = card.title || ""
        author.text = card.author || ""
        year.text = card.year || ""
        mark.text = card.progress || ""
        again.text = card.repeat || ""
        unit.text = card.unit || ""
        aliases.text = (card.aliases || []).join("\n")
        links.text = (card.links || []).join("\n")
        notes.text = card.notes || ""
        imdb.text = card.imdb || ""
        tmdb.text = card.tmdb || ""
        ani.text = ((card.parts || [])[0] || {}).id || ""
    }
    function begin(isNew, initialKind) {
        if (editing || drawer.busy) return
        editing = true
        creating = isNew
        load()
        if (isNew) kind = initialKind || "novel"
        paper.home()
        name.forceActiveFocus()
    }
    function finish() {
        paper.forceActiveFocus()
        editing = false
        editingLinks = false
        creating = false
        paper.showCard()
        paper.home()
    }
    function lines(text) { return text.split("\n").map(s=>s.trim()).filter(Boolean) }
    function sources() {
        const patch = {kind:kind,links:lines(links.text),imdb:imdb.text.trim(),tmdb:tmdb.text.trim()}
        if (!grouped && ["anime","manga","novel"].includes(kind)) {
            const id = ani.text.trim()
            if (id !== (((card.parts || [])[0] || {}).id || ""))
                patch.parts = id ? [{id:id,role:"season",total:0,watched:0}] : []
        }
        return patch
    }
    function preview() {
        const draft = sources()
        if (!draft.parts) draft.parts = card.parts || []
        draft.trackParts = !!card.trackParts
        return drawer.previewSites(draft)
    }
    function save() {
        if (!editing || !writable) return
        const patch = Object.assign(sources(), {title:name.text.trim(),status:status,author:author.text.trim(),
            year:year.text.trim(),notes:notes.text,aliases:lines(aliases.text)})
        if (!episode && !movie) patch.unit = unit.text.trim()
        if (!card.trackParts && !movie && mark.text !== (card.progress || "")) patch.progress = mark.text
        if (card.repeat && again.text !== card.repeat) patch.repeat = again.text
        if (drawer.edit(patch,creating)) finish()
    }
    function write(field) {
        if (!writable) return
        editing = true
        field.forceActiveFocus()
        field.selectAll()
        reveal(field)
    }
    function reveal(field) {
        Qt.callLater(function() {
            if (field.activeFocus) paper.reveal(field)
        })
    }
    component Caption: Ink { caps: true; color: "#74664a" }
    component Rule: Rectangle { width: form.width; height: 1; color: "#8199a6" }
    component Line: PaperField {
        onActiveFocusChanged: if (activeFocus) form.reveal(this)
        onAccepted: form.save()
    }
    component Writing: PaperText {
        width: form.width
        readOnly: !form.writable
        onActiveFocusChanged: if (activeFocus && !readOnly) {
            form.editing = true
            form.reveal(this)
        }
        onCursorRectangleChanged: if (activeFocus) form.reveal(this)
    }

    Column {
        width: parent.width; spacing: 6
        Writing {
            id: name; objectName: "cardTitle"
            placeholderText: "Title"; Accessible.name: "Title"
            font.pixelSize: form.paper.paperWidth > 425 ? 33 : 28; font.bold: true; color: "#302b20"
            Keys.onReturnPressed: author.forceActiveFocus()
        }
        Ink {
            visible: !form.editing && text.length > 0
            width: parent.width; font.pixelSize: 16; color: "#716448"
            text: [form.card.author,form.card.year].filter(Boolean).join("   ·   ")
            MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onClicked: form.write(author) }
        }
        RowLayout {
            width: parent.width; visible: form.editing; spacing: 12
            Line { id: author; placeholderText: "Author or studio"; Layout.fillWidth: true; objectName: "cardAuthor" }
            Line { id: year; placeholderText: "Year"; Layout.preferredWidth: 68 }
        }
    }
    RowLayout {
        width: parent.width
        AbstractButton {
            id: stamp; implicitWidth: stampText.implicitWidth+25; implicitHeight: 31
            rotation: -3; enabled: form.writable; hoverEnabled: true
            property color ink: form.status === "active" ? "#2d715b" : "#aa4935"
            background: Rectangle {
                border.width: 2; radius: 3; border.color: stamp.ink; color: stamp.hovered ? "#0e422617" : "transparent"
            }
            contentItem: Ink { id: stampText; caps: true; font.pixelSize: 14; text: form.ui.stateName(form.status) + " ▾"; color: stamp.ink; horizontalAlignment: Text.AlignHCenter }
            onClicked: stateMenu.open()
            PaperMenu {
                id: stateMenu; width: 180; y: parent.height
                Repeater {
                    model: ["active","planned","on-hold","completed","dropped"]
                    PaperItem {
                        required property string modelData
                        text: form.ui.stateName(modelData); marked: modelData===form.status
                        onTriggered: {
                            if (form.editing) form.status = modelData
                            else form.drawer.edit({status:modelData},false)
                        }
                    }
                }
            }
        }
        Item { Layout.fillWidth: true }
        ActionKey {
            flatInk: true; size: 13
            property int partCount: (form.card.parts || []).length
            text: form.card.review || form.card.duplicate ? "Review parts" :
                  partCount ? partCount + (partCount === 1 ? " part  ›" : " parts  ›") : "+  Add parts"
            visible: form.kind === "anime" && !form.editing
            enabled: form.writable; onClicked: form.paper.parts()
        }
    }
    Rule {}
    RowLayout {
        width: parent.width
        Column {
            Layout.fillWidth: true; spacing: 5
            Caption { text: form.movie ? "Viewing" : "Progress" }
            Ink {
                objectName: "progressLabel"
                width: parent.width; mono: true; font.bold: true; font.pixelSize: 23; color: form.paper.pen
                visible: form.movie || form.card.trackParts || !form.editing
                text: form.movie ? (form.status==="completed" ? "Watched" : "Unwatched") : form.card.label || ""
                MouseArea {
                    anchors.fill: parent; enabled: !form.movie && form.writable && !form.editing
                    cursorShape: form.card.trackParts ? Qt.PointingHandCursor : Qt.IBeamCursor
                    onClicked: form.card.trackParts ? form.paper.parts() : form.write(mark)
                }
            }
            RowLayout {
                width: parent.width; visible: !form.movie && !form.card.trackParts && form.editing
                Line { id: unit; visible: !form.episode; placeholderText: "Ch"; Layout.preferredWidth: 72 }
                Line {
                    id: mark; objectName: "cardProgress"; font.family: "Liberation Mono"
                    font.pixelSize: 22; font.bold: true; Layout.fillWidth: true
                    placeholderText: form.episode ? "S1E4" : "Chapter or label"
                }
            }
        }
        ActionKey {
            text: form.movie ? "✓ Watched" : "+ 1"; dark: true; size: 16; Layout.preferredHeight: 38
            visible: !form.editing
            enabled: !!form.card.canStep && form.writable
            onClicked: form.drawer.step(form.drawer.selected,false)
        }
    }
    RowLayout {
        width: parent.width; visible: !form.movie && !form.creating
        Ink {
            Layout.fillWidth: true; text: form.card.available ? "Latest   "+form.card.available : "No release data"
            color: form.card.fresh ? "#a9442c" : "#76694e"; font.bold: !!form.card.fresh; font.pixelSize: 14
        }
        ActionKey {
            text: "Refresh"; size: 13; flatInk: true
            visible: !form.editing && (form.kind === "series" ? !!form.card.tmdb : (form.card.parts || []).length > 0)
            enabled: form.writable && !form.ui.demo; onClicked: form.drawer.refresh()
        }
        ActionKey {
            text: form.card.repeat ? "Stop repeat" : "Repeat"; size: 13; flatInk: true
            visible: !form.editing && !!form.card.position && form.card.position !== "0"
            enabled: form.writable
            onClicked: form.drawer.progress(form.card.repeat ? "" : form.episode ? "S1E0" : "0",true)
        }
    }
    RowLayout {
        width: parent.width; visible: !!form.card.repeat; enabled: form.writable
        Caption { text: "Repeat" }
        Line { id: again; visible: form.editing; Layout.fillWidth: true; placeholderText: "Repeat position" }
        Ink {
            visible: !form.editing; Layout.fillWidth: true; text: form.card.repeat || ""; mono: true
            color: form.paper.pen; font.bold: true
            MouseArea { anchors.fill: parent; onClicked: form.write(again); cursorShape: Qt.IBeamCursor }
        }
        ActionKey { visible: !form.editing; text: "+ 1"; onClicked: form.drawer.step(form.drawer.selected,true) }
    }
    Rule {}
    Column {
        width: parent.width; spacing: 5
        RowLayout {
            width: parent.width; height: 24
            Caption { text: form.editingLinks ? "Links · one per line" : "Links" }
            Item { Layout.fillWidth: true }
            ActionKey {
                text: form.editingLinks ? "Done" : links.text.trim() ? "Edit links" : "+  Add link"
                flatInk: true; size: 13; enabled: form.writable
                onClicked: {
                    if (form.editingLinks && !form.drawer.checkLinks(form.lines(links.text))) return
                    form.editingLinks = !form.editingLinks
                    if (form.editingLinks) { form.editing = true; links.forceActiveFocus(); links.cursorPosition=links.length }
                }
            }
        }
        SiteLinks {
            objectName: "linkPreview"; width: parent.width; visible: !form.editingLinks
            drawer: form.drawer
            sites: form.editingLinks ? [] : form.editing ? form.preview() : form.card.sites || []
        }
        Writing {
            id: links; objectName: "cardLinks"; visible: form.editingLinks; font.family: "Lato"; font.pixelSize: 15
            ruledLines: 2; placeholderText: "Paste a web address"
        }
    }
    Column {
        width: parent.width; spacing: 4
        Caption { text: "Notes" }
        Writing {
            id: notes; objectName: "cardNotes"
            font.italic: true; font.pixelSize: 18; ruledLines: 4
            placeholderText: "Write a note…"; Accessible.name: "Notes"
        }
    }
    Ink {
        width: parent.width; wrapMode: Text.Wrap; font.pixelSize: 14; color: "#776649"
        text: (form.card.aliases || []).join("  ·  "); visible: !form.editing && text !== ""
        MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onClicked: form.write(aliases) }
    }
    Column {
        width: parent.width; visible: form.editing; spacing: 10
        Caption { text: "Provider IDs" }
        RowLayout {
            width: parent.width; spacing: 10
            Line {
                id: ani; placeholderText: "AniList"; Layout.fillWidth: true
                visible: ["anime","manga","novel"].includes(form.kind) && !form.grouped
            }
            Line { id: imdb; placeholderText: "IMDb"; Layout.fillWidth: true }
            Line { id: tmdb; placeholderText: "TMDB"; Layout.fillWidth: true }
        }
        Ink { visible: form.grouped; text: "Change AniList IDs in Parts."; font.italic: true }
        Caption { text: "Alternate titles · one per line" }
        Writing { id: aliases; ruledLines: 2; font.pixelSize: 16 }
    }
}

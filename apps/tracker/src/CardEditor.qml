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
    property string errorMessage
    property bool showTmdb: false
    property var drafts: ({})
    property string kind
    property string status
    readonly property bool movie: kind === "movie"
    readonly property bool episode: kind === "anime" || kind === "series"
    readonly property bool grouped: !!card.trackParts || (card.parts || []).length > 1
    readonly property bool writable: !drawer.busy && (creating || (paper.hasCard && !card.archived))
    readonly property bool reading: !movie && !episode
    readonly property bool hasImdb: movie || episode || !!card.imdb
    readonly property bool hasAniList: !grouped && (reading || kind === "anime")
    spacing: creating ? 11 : 14

    function load() {
        errorMessage = ""
        showTmdb = !!card.tmdb && !card.tmdbFromImdb
        drafts = {}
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
        tmdb.text = showTmdb ? card.tmdb : ""
        ani.text = ((card.parts || [])[0] || {}).id || ""
    }
    function begin(isNew, initialKind) {
        if (editing || drawer.busy) return
        editing = true
        creating = isNew
        load()
        if (isNew) {
            kind = initialKind || "novel"
            status = "active"
        }
        paper.home()
        name.forceActiveFocus()
    }
    function chooseType(next) {
        if (!movie) drafts[episode ? "episode" : "chapter"] = mark.text
        if (hasAniList) drafts[kind === "anime" ? "anime" : "manga"] = ani.text
        if (hasImdb) drafts[movie ? "film" : "tv"] = tmdb.text
        kind = next
        tmdb.text = drafts[movie ? "film" : "tv"] || ""
        showTmdb = !!tmdb.text
        mark.text = drafts[episode ? "episode" : "chapter"] || ""
        ani.text = drafts[kind === "anime" ? "anime" : "manga"] || ""
        errorMessage = ""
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
        const patch = {kind:kind,links:lines(links.text)}
        if (hasImdb && (imdb.text.trim() || card.imdb)) patch.imdb = imdb.text.trim()
        if (tmdb.visible && (tmdb.text.trim() || (card.tmdb && !card.tmdbFromImdb))) patch.tmdb = tmdb.text.trim()
        if (hasAniList) {
            const id = drawer.aniListId(ani.text,kind) || ani.text.trim()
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
        const patch = Object.assign(sources(), {title:name.text.trim(),status:status,
            notes:notes.text,aliases:lines(aliases.text)})
        if (reading || !creating) patch.author = author.text.trim()
        if (movie || !creating) patch.year = year.text.trim()
        if (!episode && !movie) patch.unit = unit.text.trim()
        if (!card.trackParts && !movie && mark.text !== (card.progress || "")) patch.progress = mark.text
        if (card.repeat && again.text !== card.repeat) patch.repeat = again.text
        const issue = drawer.draftIssue(patch,creating)
        if (issue.message) {
            if (issue.field === "links" && !creating) editingLinks = true
            const fields = {title:name,progress:mark,repeat:again,anilist:ani,imdb:imdb,tmdb:tmdb,links:links}
            errorMessage = issue.message
            write(fields[issue.field])
            return
        }
        errorMessage = ""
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
    component StatusStamp: AbstractButton {
        id: stamp; implicitWidth: stampText.implicitWidth+25; implicitHeight: 31
        rotation: -3; enabled: form.writable; hoverEnabled: true
        property color ink: form.status === "active" ? "#2d715b" : "#aa4935"
        background: Rectangle {
            border.width: 2; radius: 3; border.color: stamp.ink; color: stamp.hovered ? "#0e422617" : "transparent"
        }
        contentItem: Ink { id: stampText; caps: true; font.pixelSize: 14; text: form.ui.stateName(form.status) + " ▾"; color: stamp.ink; horizontalAlignment: Text.AlignHCenter }
        Accessible.name: "Status, " + form.ui.stateName(form.status)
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
    component Caption: Ink { caps: true; color: "#74664a" }
    component Rule: Rectangle { width: form.width; height: 1; color: "#8199a6" }
    component Line: PaperField {
        onActiveFocusChanged: if (activeFocus) form.reveal(this)
        onTextChanged: if (activeFocus) form.errorMessage = ""
        onAccepted: {
            if (!form.creating) { form.save(); return }
            if (this === author || this === unit) mark.forceActiveFocus()
            else if (this === mark && ani.visible) ani.forceActiveFocus()
            else if ((this === mark || this === year || this === ani) && imdb.visible) imdb.forceActiveFocus()
            else if (this === imdb && tmdb.visible) tmdb.forceActiveFocus()
            else links.forceActiveFocus()
        }
    }
    component Writing: PaperText {
        width: form.width
        readOnly: !form.writable
        onActiveFocusChanged: if (activeFocus && !readOnly) {
            form.editing = true
            form.reveal(this)
        }
        onCursorRectangleChanged: if (activeFocus) form.reveal(this)
        onTextChanged: if (activeFocus) form.errorMessage = ""
    }

    Column {
        width: parent.width; spacing: 6
        RowLayout {
            width: parent.width; spacing: 10
            Writing {
                id: name; objectName: "cardTitle"
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0
                placeholderText: "Title"; Accessible.name: "Title"
                font.pixelSize: form.paper.paperWidth > 425 ? 33 : 28; font.bold: true; color: "#302b20"
                Keys.onReturnPressed: {
                    if (author.visible) author.forceActiveFocus()
                    else if (year.visible) year.forceActiveFocus()
                    else mark.forceActiveFocus()
                }
            }
            StatusStamp { visible: form.creating; Layout.alignment: Qt.AlignTop; Layout.topMargin: 4; Layout.rightMargin: 2 }
        }
        Ink {
            visible: !form.editing && text.length > 0
            width: parent.width; font.pixelSize: 16; color: "#716448"
            text: [form.card.author,form.card.year].filter(Boolean).join("   ·   ")
            MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onClicked: form.write(author) }
        }
        RowLayout {
            width: parent.width; visible: form.editing && (!form.creating || form.reading || form.movie); spacing: 12
            Line {
                id: author; objectName: "cardAuthor"; visible: form.reading || !form.creating
                placeholderText: form.reading ? "Author" : "Studio"; Layout.fillWidth: true
            }
            Line {
                id: year; objectName: "cardYear"; visible: form.movie || !form.creating
                placeholderText: "Year"; Layout.preferredWidth: 68; Layout.fillWidth: form.creating
            }
        }
    }
    RowLayout {
        width: parent.width
        visible: !form.creating
        StatusStamp {}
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
    Rule { visible: !form.creating }
    RowLayout {
        width: parent.width; visible: !form.creating || !form.movie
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
                    placeholderText: form.episode ? "S01E02" : "Chapter or label"
                    Accessible.name: form.episode ? "Season and episode" : "Progress"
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
            visible: !form.editing && !!form.card.canRefresh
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
    Rule { visible: !form.creating }
    Column {
        width: parent.width; spacing: 5
        RowLayout {
            width: parent.width; height: 24
            Caption { text: form.editingLinks ? "Links · one per line" : "Links" }
            Item { Layout.fillWidth: true }
            ActionKey {
                visible: form.editing && form.hasImdb && !form.showTmdb
                text: "+ TMDB"; size: 13; flatInk: true; Layout.preferredHeight: 26
                onClicked: { form.showTmdb = true; tmdb.forceActiveFocus() }
            }
            ActionKey {
                visible: !form.creating
                text: form.editingLinks ? "Done" : links.text.trim() ? "Edit links" : "+  Add link"
                flatInk: true; size: 13; enabled: form.writable
                onClicked: {
                    if (form.editingLinks && !form.drawer.checkLinks(form.lines(links.text))) return
                    form.editingLinks = !form.editingLinks
                    if (form.editingLinks) { form.editing = true; links.forceActiveFocus(); links.cursorPosition=links.length }
                }
            }
        }
        Line {
            id: ani; objectName: "cardAniList"; width: parent.width
            visible: form.editing && form.hasAniList
            placeholderText: "AniList link or ID"; Accessible.name: placeholderText
        }
        Ink { visible: form.editing && form.grouped; text: "Change AniList links in Parts."; font.italic: true }
        Line {
            id: imdb; objectName: "cardImdb"; width: parent.width
            visible: form.editing && form.hasImdb
            placeholderText: "IMDb title link or ID"; Accessible.name: placeholderText
        }
        Line {
            id: tmdb; objectName: "cardTmdb"; width: parent.width
            visible: form.editing && form.showTmdb && (form.hasImdb || !!form.card.tmdb)
            placeholderText: form.movie ? "TMDB movie link or ID" : "TMDB TV link or ID"
            Accessible.name: placeholderText
        }
        SiteLinks {
            objectName: "linkPreview"; width: parent.width; visible: !form.editingLinks && sites.length > 0
            drawer: form.drawer
            sites: form.editingLinks ? [] : form.editing ? form.preview() : form.card.sites || []
        }
        Writing {
            id: links; objectName: "cardLinks"; visible: form.creating || form.editingLinks; font.family: "Lato"; font.pixelSize: 15
            ruledLines: form.creating ? 1 : 2
            placeholderText: form.creating ? "Other links · one per line" : "Paste a web address"
            Accessible.name: "Web links"
        }
    }
    Column {
        width: parent.width; spacing: 4
        Caption { text: "Notes" }
        Writing {
            id: notes; objectName: "cardNotes"
            font.italic: true; font.pixelSize: 18; ruledLines: form.creating ? 2 : 4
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
        Caption { text: "Alternate titles · one per line" }
        Writing { id: aliases; ruledLines: 2; font.pixelSize: 16 }
    }
}

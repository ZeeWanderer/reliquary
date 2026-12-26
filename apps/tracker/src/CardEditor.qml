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
    property string initialKind
    property bool quick: false
    property var original: ({})
    readonly property var input: editing ? fields() : ({})
    readonly property bool modified: editing && (Object.keys(input).some(k => input[k] !== original[k]) ||
                                                (creating && Object.values(drafts).some(Boolean)))
    readonly property bool quickProgress: quick && modified &&
        Object.keys(input).every(k => k === "progress" || k === "repeat" || input[k] === original[k])
    onInputChanged: paper.queueDraft()
    onEditingLinksChanged: paper.queueDraft()
    onShowTmdbChanged: paper.queueDraft()
    property bool editingLinks: false
    property bool linksTouched: false
    readonly property bool showingLinks: creating || editingLinks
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
    spacing: paper.height < 650 ? 9 : creating ? 11 : 14

    // Compare values, so undo and opening a field without typing both
    // leave the sheet free to follow the next selection.
    function fields() {
        return {kind:kind,status:status,title:name.text,author:author.text,year:year.text,
                progress:mark.text,repeat:again.text,unit:unit.text,aliases:aliases.text,links:links.text,
                notes:notes.text,imdb:imdb.text,tmdb:tmdb.text,anilist:ani.text}
    }
    function restore(entry) {
        creating = entry.creating
        initialKind = entry.initialKind
        load()
        const f = entry.fields
        kind = f.kind
        status = f.status
        name.text = f.title
        author.text = f.author
        year.text = f.year
        mark.text = f.progress
        again.text = f.repeat
        unit.text = f.unit
        aliases.text = f.aliases
        links.text = f.links
        notes.text = f.notes
        imdb.text = f.imdb
        tmdb.text = f.tmdb
        ani.text = f.anilist
        drafts = entry.hidden
        showTmdb = entry.showTmdb
        linksTouched = entry.linksTouched
        editingLinks = entry.editingLinks
        editing = true
    }
    function snapshot() {
        return {creating:creating,initialKind:initialKind,fields:fields(),hidden:drafts,
                showTmdb:showTmdb,linksTouched:linksTouched,editingLinks:editingLinks}
    }
    function load() {
        errorMessage = ""
        linksTouched = false
        showTmdb = !!card.tmdb && !card.tmdbFromImdb
        drafts = {}
        kind = creating ? initialKind : card.kind || "novel"
        status = creating ? "active" : card.status || "planned"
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
        original = fields()
    }
    function begin(isNew, initialKind) {
        if (editing || drawer.busy) return
        form.initialKind = initialKind || "novel"
        creating = isNew
        load()
        editing = true
        if (isNew) paper.home()
        if (isNew || paper.atTop) name.forceActiveFocus()
        else paper.focusPaper()
    }
    function chooseType(next) {
        // Only keep values for inactive fields here. They still count as
        // edits if the original type is selected again.
        const hidden = Object.assign({},drafts)
        function restore(key) {
            const value = hidden[key] || ""
            delete hidden[key]
            return value
        }
        if (!movie) hidden[episode ? "episode" : "chapter"] = mark.text
        if (hasAniList) hidden[kind === "anime" ? "anime" : "manga"] = ani.text
        if (hasImdb) hidden[movie ? "film" : "tv"] = tmdb.text
        kind = next
        tmdb.text = hasImdb ? restore(movie ? "film" : "tv") : ""
        showTmdb = !!tmdb.text
        mark.text = movie ? "" : restore(episode ? "episode" : "chapter")
        ani.text = hasAniList ? restore(kind === "anime" ? "anime" : "manga") : ""
        drafts = hidden
        errorMessage = ""
        name.forceActiveFocus()
    }
    function finish(keepFocus) {
        quick = false
        if (paper.activeFocus && !keepFocus) paper.focusPaper()
        editingLinks = false
        creating = false
        editing = false
    }
    function lines(text) { return text.split("\n").map(s=>s.trim()).filter(Boolean) }
    function sources(f,base) {
        const patch = {kind:f.kind,links:lines(f.links)}
        if ((["anime","series","movie"].includes(f.kind) || base.imdb) && (f.imdb.trim() || base.imdb))
            patch.imdb = f.imdb.trim()
        if (f.tmdb.trim() || (base.tmdb && !base.tmdbFromImdb)) patch.tmdb = f.tmdb.trim()
        if (!base.trackParts && (base.parts || []).length <= 1 && ["novel","manga","anime"].includes(f.kind)) {
            const id = drawer.aniListId(f.anilist,f.kind) || f.anilist.trim()
            if (id !== (base.parts?.[0]?.id || ""))
                patch.parts = id ? [{id:id,role:"season",total:0,watched:0}] : []
        }
        return patch
    }
    function preview() {
        const draft = sources(fields(),card)
        if (card.tmdbFromImdb && !showTmdb && imdb.text.trim() === (card.imdb || "") &&
                links.text === (card.links || []).join("\n"))
            draft.tmdb = card.tmdb
        if (!draft.parts) draft.parts = card.parts || []
        draft.trackParts = !!card.trackParts
        return drawer.previewSites(draft)
    }
    // Both Save and Save all derive changes from the same unparsed input.
    function changes(entry) {
        const f = entry.fields, base = entry.card
        const isMovie = f.kind === "movie"
        const isReading = f.kind === "novel" || f.kind === "manga"
        const patch = Object.assign(sources(f,base), {title:f.title.trim(),status:f.status,
            notes:f.notes,aliases:lines(f.aliases)})
        if (isReading || !entry.creating) patch.author = f.author.trim()
        if (isMovie || !entry.creating) patch.year = f.year.trim()
        if (isReading) patch.unit = f.unit.trim()
        if (!base.trackParts && !isMovie && f.progress !== (base.progress || "")) patch.progress = f.progress
        if (base.repeat && f.repeat !== base.repeat) patch.repeat = f.repeat
        for (const key of ["author","year","unit","notes","aliases","links"])
            if (base[key] === undefined && !patch[key]?.length) delete patch[key]
        return patch
    }
    function save(quiet = false) {
        if (!editing || !writable) return false
        const patch = quickProgress ? {kind:kind,title:card.title} :
                                     changes({fields:fields(),card:card,creating:creating})
        if (quickProgress) {
            if (mark.text !== original.progress) patch.progress = mark.text
            if (again.text !== original.repeat) patch.repeat = again.text
        }
        quick = false
        const issue = drawer.draftIssue(patch,creating)
        if (issue.message) {
            if (!creating && ["links","imdb","tmdb","anilist"].includes(issue.field)) editingLinks = true
            const fields = {title:name,progress:mark,repeat:again,anilist:ani,imdb:imdb,tmdb:tmdb,links:links}
            errorMessage = issue.message
            if (!quiet) write(fields[issue.field])
            return false
        }
        errorMessage = ""
        return creating ? drawer.edit(patch,true) : drawer.saveDraft(card.id,card.revision,patch)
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
        contentItem: Ink { id: stampText; caps: true; font.pixelSize: 14; text: form.ui.stateName(form.status) + (form.card.archived ? "" : " ▾"); color: stamp.ink; horizontalAlignment: Text.AlignHCenter }
        Accessible.name: "Status, " + form.ui.stateName(form.status)
        onClicked: stateMenu.toggle()
        PaperMenu {
            id: stateMenu; width: 180; y: parent.height
            Repeater {
                model: form.ui.statuses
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
        readOnly: !form.writable
        ruled: form.editing
        onActiveFocusChanged: {
            if (activeFocus && !readOnly) {
                if (!form.editing) form.quick = this === mark || this === again
                form.editing = true
                form.reveal(this)
            } else if (form.quick && (this === mark || this === again)) {
                form.paper.finishProgress(this)
            }
        }
        onTextChanged: if (activeFocus) form.errorMessage = ""
        onAccepted: {
            if (!form.creating) { form.paper.save(); return }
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
        width: parent.width; spacing: form.creating ? 6 : 10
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
        RowLayout {
            width: parent.width; visible: !form.creating || form.reading || form.movie; spacing: 12
            StatusStamp { visible: !form.creating; Layout.preferredHeight: 33; Layout.rightMargin: 4 }
            Line {
                id: author; objectName: "cardAuthor"; visible: form.reading || !form.creating
                Accessible.name: form.reading ? "Author" : "Studio"
                placeholderText: form.editing ? Accessible.name : ""; color: "#716448"
                Layout.fillWidth: true; Layout.minimumWidth: 0
            }
            Line {
                id: year; objectName: "cardYear"; visible: form.movie || !form.creating
                Accessible.name: "Year"; color: "#716448"
                placeholderText: form.editing ? "Year" : ""; Layout.preferredWidth: 68; Layout.fillWidth: form.creating
            }
        }
    }
    Rule { visible: !form.creating }
    RowLayout {
        width: parent.width; visible: !form.creating || !form.movie
        Column {
            Layout.fillWidth: true; spacing: 5
            Caption { text: form.movie ? "Viewing" : "Progress" }
            Ink {
                width: parent.width; mono: true; font.bold: true; font.pixelSize: 23; color: form.paper.pen
                visible: form.movie || !!form.card.trackParts
                text: form.movie ? (form.status==="completed" ? "Watched" : "Unwatched") : form.card.label || ""
                MouseArea {
                    anchors.fill: parent; enabled: !!form.card.trackParts && form.writable && !form.editing
                    cursorShape: Qt.PointingHandCursor
                    onClicked: form.paper.parts()
                }
            }
            RowLayout {
                objectName: "progressLabel"
                width: parent.width; spacing: 10; visible: !form.movie && !form.card.trackParts
                Line {
                    id: unit
                    visible: !form.episode && (form.creating || /^\d/.test(form.card.progress || ""))
                    font.family: "Liberation Mono"; font.pixelSize: 23; font.bold: true
                    placeholderText: "Ch"; Accessible.name: "Progress unit"
                    placeholderTextColor: form.paper.pen
                    Layout.preferredWidth: Math.max(2, Math.min(text.length, 8))*14 + 2
                }
                Line {
                    id: mark; objectName: "cardProgress"; font.family: "Liberation Mono"
                    font.pixelSize: 23; font.bold: true; Layout.fillWidth: true; Layout.minimumWidth: 0
                    placeholderText: !form.editing ? "Not started" : form.episode ? "S01E02" : "Chapter or label"
                    Accessible.name: form.episode ? "Season and episode" : "Progress"
                }
            }
        }
        ActionKey {
            flatInk: true; size: 13
            property int partCount: (form.card.parts || []).length
            text: form.card.review || form.card.duplicate ? "Review parts" :
                  partCount ? partCount + (partCount === 1 ? " part  ›" : " parts  ›") : "+  Add parts"
            visible: form.kind === "anime" && !form.editing && !form.card.archived
            enabled: form.writable; onClicked: form.paper.parts()
        }
        StepKey {
            objectName: "cardStep"; ui: form.ui; card: form.card; rowIndex: form.drawer.selected
            dark: true; size: 16; Layout.preferredHeight: 38
            visible: !form.editing && !form.card.archived
        }
    }
    RowLayout {
        width: parent.width; visible: !form.movie && !form.creating
        Ink {
            Layout.fillWidth: true; Layout.preferredHeight: 34
            text: form.card.available ? "Latest   "+form.card.available : "No release data"
            color: form.card.fresh ? "#a9442c" : "#76694e"; font.bold: !!form.card.fresh; font.pixelSize: 14
        }
        ActionKey {
            text: "Refresh"; size: 13; flatInk: true
            visible: !form.editing && !form.card.archived && !!form.card.canRefresh
            enabled: form.writable && !form.ui.demo; onClicked: form.drawer.refresh()
        }
        ActionKey {
            text: form.card.repeat ? "Stop repeat" : "Repeat"; size: 13; flatInk: true
            visible: !form.editing && !form.card.archived && !!form.card.position && form.card.position !== "0"
            enabled: form.writable
            onClicked: form.drawer.progress(form.card.repeat ? "" : form.episode ? "S1E0" : "0",true)
        }
    }
    RowLayout {
        width: parent.width; visible: !!form.card.repeat; enabled: form.writable
        Caption { text: "Repeat" }
        Line {
            id: again; Layout.fillWidth: true; Layout.preferredHeight: 34; placeholderText: "Repeat position"
            font.family: "Liberation Mono"; font.bold: true
        }
        StepKey {
            ui: form.ui; card: form.card; rowIndex: form.drawer.selected; repeat: true; dark: true
            visible: !form.editing && !form.card.archived
        }
    }
    Rule { visible: !form.creating }
    Column {
        width: parent.width; spacing: 5
        RowLayout {
            width: parent.width; height: 24
            Caption { text: form.editingLinks ? "Links · one per line" : "Links" }
            Item { Layout.fillWidth: true }
            ActionKey {
                visible: form.showingLinks && form.hasImdb && !form.showTmdb
                text: "+ TMDB"; size: 13; flatInk: true; Layout.preferredHeight: 26
                onClicked: { form.showTmdb = true; tmdb.forceActiveFocus() }
            }
            ActionKey {
                visible: !form.creating && !form.card.archived
                text: form.editingLinks ? "Done" : sitePreview.sites.length ? "Edit links" : "+  Add link"
                flatInk: true; size: 13; enabled: form.writable
                onClicked: {
                    if (form.editingLinks && !form.drawer.checkLinks(form.lines(links.text))) return
                    form.editingLinks = !form.editingLinks
                    if (form.editingLinks) {
                        form.editing = true
                        form.linksTouched = true
                        const provider = [ani,imdb,tmdb].find(field => field.visible && field.text)
                        if (provider) form.write(provider)
                        else { links.forceActiveFocus(); links.cursorPosition=links.length }
                    }
                }
            }
        }
        Line {
            id: ani; objectName: "cardAniList"; width: parent.width
            visible: form.showingLinks && form.hasAniList
            placeholderText: "AniList link or ID"; Accessible.name: placeholderText
        }
        Ink { visible: form.showingLinks && form.grouped; text: "Change AniList links in Parts."; font.italic: true }
        Line {
            id: imdb; objectName: "cardImdb"; width: parent.width
            visible: form.showingLinks && form.hasImdb
            placeholderText: "IMDb title link or ID"; Accessible.name: placeholderText
        }
        Line {
            id: tmdb; objectName: "cardTmdb"; width: parent.width
            visible: form.showingLinks && form.showTmdb && (form.hasImdb || !!form.card.tmdb)
            placeholderText: form.movie ? "TMDB movie link or ID" : "TMDB TV link or ID"
            Accessible.name: placeholderText
        }
        SiteLinks {
            id: sitePreview; objectName: "linkPreview"; width: parent.width; visible: !form.editingLinks && sites.length > 0
            drawer: form.drawer
            sites: form.editingLinks ? [] : form.creating || form.linksTouched ? form.preview() : form.card.sites || []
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
            placeholderText: readOnly ? "No notes" : "Write a note…"; Accessible.name: "Notes"
        }
    }
    Column {
        width: parent.width; visible: form.editing || aliases.length > 0; spacing: 8
        Caption { text: form.editing ? "Alternate titles · one per line" : "Alternate titles" }
        Writing { id: aliases; ruledLines: form.editing ? 2 : 0; font.pixelSize: 16 }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The displayed card and the draft share the same sheet and text controls.
Column {
    id: form
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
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
    onInputChanged: {
        if (editing && !paper.changing) paper.ui.keepEditing()
        paper.queueDraft()
    }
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
        return creating ? drawer.edit(patch,true,paper.key) : drawer.saveDraft(card.id,card.revision,patch)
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
        property color ink: form.status === "active" ? form.printingFinish.status : form.printingFinish.alert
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
    component Caption: Ink { caps: true; color: form.printingFinish.caption }
    component Rule: Rectangle { width: form.width; height: 1; color: form.printingFinish.rule }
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
                font.pixelSize: form.paper.paperWidth > 425 ? 33 : 28; font.bold: true; color: form.printingFinish.ink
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
                placeholderText: form.editing ? Accessible.name : ""; color: form.printingFinish.detail
                Layout.fillWidth: true; Layout.minimumWidth: 0
            }
            Line {
                id: year; objectName: "cardYear"; visible: form.movie || !form.creating
                Accessible.name: "Year"; color: form.printingFinish.detail
                placeholderText: form.editing ? "Year" : ""; Layout.preferredWidth: 68; Layout.fillWidth: form.creating
            }
        }
    }
    Rule { visible: !form.creating }
    // Measure saved positions so typing never rearranges the sheet. Give the
    // two counters equal space and move release information out of their way.
    GridLayout {
        id: ledger
        width: parent.width; visible: !form.creating || !form.movie
        columnSpacing: width < 430 ? 22 : 34; rowSpacing: 10
        readonly property int counters: second.visible ? 2 : 1
        readonly property int longest: Math.ceil(Math.max(first.advance, second.visible ? second.advance : 0))
        readonly property int valueSize: first.width < Math.max(180, longest+58) ? 20 : 23
        readonly property int fieldWidth: Math.max(form.reading ? 116 : 96, longest+4)
        readonly property int minimum: Math.max(156, first.headingWidth, second.visible ? second.headingWidth : 0,
                                                Math.ceil(longest*20/23)+58)
        readonly property int spare: width - (minimum + columnSpacing)*counters
        readonly property bool inlineLatest: latest.visible && spare >= 140
        columns: inlineLatest ? counters + 1 : width >= 2*minimum + columnSpacing ? counters : 1

        component Divider: Rectangle {
            required property bool horizontal
            color: form.printingFinish.line; x: horizontal ? 0 : -ledger.columnSpacing/2; y: horizontal ? 0 : 4
            width: horizontal ? parent.width : 1; height: horizontal ? 1 : parent.height-4
        }

        component Counter: Item {
            id: counter
            default property alias fields: well.data
            property bool repeat: false
            readonly property bool parts: !repeat && form.kind === "anime" && !form.card.archived && !form.creating
            readonly property bool toggle: !form.card.archived && !form.movie &&
                (repeat || (!second.visible && !!form.card.position && form.card.position !== "0"))
            required property string savedLabel
            readonly property real advance: measure.advanceWidth
            readonly property real headingWidth: heading.implicitWidth + (parts ? mapping.implicitWidth : 0)
                                                 + (toggle ? switchRepeat.implicitWidth : 0)
            Layout.fillWidth: true; Layout.preferredWidth: 1; implicitHeight: 62
            Divider { visible: counter.repeat; horizontal: ledger.columns === 1 }
            TextMetrics {
                id: measure
                font.family: "Liberation Mono"; font.pixelSize: 23; font.bold: true
                text: counter.savedLabel
            }
            Row {
                Caption {
                    id: heading; height: 24
                    text: counter.repeat ? "Repeat" : form.movie ? "Viewing" : "Progress"
                }
                PaperAction {
                    id: mapping; height: 24; size: 13; treatment: PaperAction.Label
                    readonly property int partCount: (form.card.parts || []).length
                    text: form.card.review || form.card.duplicate ? "Review parts" :
                          partCount ? partCount + (partCount === 1 ? " part  ›" : " parts  ›") : "+  Add parts"
                    visible: counter.parts && !form.editing
                    enabled: form.writable; onClicked: form.paper.parts()
                }
                PaperAction {
                    id: switchRepeat; height: 24; size: 13; treatment: PaperAction.Label
                    text: counter.repeat ? "Stop" : "Repeat"
                    hint: counter.repeat ? "Stop repeat" : "Start repeat"
                    visible: counter.toggle && !form.editing
                    enabled: form.writable
                    onClicked: form.drawer.progress(counter.repeat ? "" : form.episode ? "S1E0" : "0",true)
                }
            }
            Item {
                id: well; y: 24; height: 38
                width: step.visible ? Math.min(parent.width-step.width-8, ledger.fieldWidth) : parent.width
            }
            StepKey {
                id: step; objectName: counter.repeat ? "repeatStep" : "cardStep"
                ui: form.ui; card: form.card; rowIndex: form.drawer.selected; repeat: counter.repeat
                x: well.width + 8; y: 25; height: 36; size: 16
                width: form.movie ? implicitWidth : 46
                visible: !form.editing && !form.card.archived
            }
        }
        Counter {
            id: first
            savedLabel: form.movie || form.card.position ? form.card.label || "" : ""
            readonly property bool empty: !form.movie && !form.card.position && !form.editing
            Ink {
                anchors.fill: parent; mono: !first.empty; font.bold: true; font.pixelSize: first.empty ? 16 : ledger.valueSize
                color: first.empty ? form.printingFinish.placeholder : form.paper.pen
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
                anchors.fill: parent; spacing: 8; visible: !form.movie && !form.card.trackParts
                Line {
                    id: unit
                    visible: !form.episode && (form.creating || /^\d/.test(form.card.progress || ""))
                    font.family: "Liberation Mono"; font.pixelSize: ledger.valueSize; font.bold: true; bottomPadding: 0
                    placeholderText: "Ch"; Accessible.name: "Progress unit"
                    placeholderTextColor: form.paper.pen
                    Layout.preferredWidth: Math.max(2, Math.min(text.length, 8))*ledger.valueSize*0.6 + 2
                }
                Line {
                    id: mark; objectName: "cardProgress"; font.family: first.empty ? "Lato" : "Liberation Mono"
                    font.pixelSize: first.empty ? 16 : ledger.valueSize; font.bold: true; bottomPadding: 0
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    placeholderText: !form.editing ? "Not started" : form.episode ? "S01E02" : "Chapter or label"
                    Accessible.name: form.episode ? "Season and episode" : "Progress"
                }
            }
        }
        Counter {
            id: second; repeat: true; visible: !!form.card.repeat
            readonly property bool hasUnit: form.reading && /^\d/.test(form.card.repeat || "")
            savedLabel: (hasUnit ? (form.card.unit || "Ch")+" " : "") + (form.card.repeat || "")
            RowLayout {
                anchors.fill: parent; spacing: 8
                Ink {
                    visible: second.hasUnit
                    text: unit.text || "Ch"; color: form.paper.pen; mono: true; font.bold: true
                    font.pixelSize: ledger.valueSize
                    Layout.maximumWidth: second.width/2
                }
                Line {
                    id: again; objectName: "repeatProgress"; Accessible.name: "Repeat position"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    font.family: "Liberation Mono"; font.pixelSize: ledger.valueSize; font.bold: true; bottomPadding: 0
                }
            }
        }
        Item {
            id: latest; objectName: "latestRelease"
            visible: !form.creating && !form.movie && (!!form.card.available || (!form.card.archived && !!form.card.canRefresh))
            Layout.columnSpan: ledger.inlineLatest ? 1 : ledger.columns
            Layout.fillWidth: !ledger.inlineLatest
            Layout.preferredWidth: ledger.inlineLatest ? Math.min(205, ledger.spare) : 1
            implicitHeight: ledger.inlineLatest ? first.implicitHeight : 34
            Divider { horizontal: !ledger.inlineLatest }
            Caption { id: releaseTitle; text: "Latest"; height: ledger.inlineLatest ? 24 : parent.height }
            Ink {
                id: release; mono: true; font.pixelSize: ledger.inlineLatest ? 20 : 17
                x: ledger.inlineLatest ? 0 : releaseTitle.width+12
                y: ledger.inlineLatest ? 24 : 0; height: ledger.inlineLatest ? 38 : parent.height
                width: Math.min(implicitWidth, parent.width-x-(ledger.inlineLatest ? 0 : refresh.width))
                text: form.card.available || "—"
                color: form.card.fresh ? form.printingFinish.alert : form.printingFinish.note; font.bold: !!form.card.fresh
            }
            PaperAction {
                id: refresh; text: "Refresh"; size: 13; treatment: PaperAction.Label
                x: ledger.inlineLatest ? releaseTitle.width : release.x+release.width
                height: releaseTitle.height
                visible: !form.editing && !form.card.archived && !!form.card.canRefresh
                enabled: form.writable && !form.ui.demo; onClicked: form.drawer.refresh()
            }
        }
    }
    Rule { visible: !form.creating }
    Column {
        width: parent.width; spacing: 5
        RowLayout {
            width: parent.width; height: 24
            Caption { text: form.editingLinks ? "Links · one per line" : "Links" }
            Item { Layout.fillWidth: true }
            PaperAction {
                visible: form.showingLinks && form.hasImdb && !form.showTmdb
                text: "+ TMDB"; size: 13; treatment: PaperAction.Label; Layout.preferredHeight: 26
                onClicked: { form.showTmdb = true; tmdb.forceActiveFocus() }
            }
            PaperAction {
                visible: !form.creating && !form.card.archived
                text: form.editingLinks ? "Done" : sitePreview.sites.length ? "Edit links" : "+  Add link"
                treatment: PaperAction.Label; size: 13; enabled: form.writable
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
        Writing {
            id: aliases; objectName: "cardAliases"; Accessible.name: "Alternate titles"
            ruledLines: form.editing ? 2 : 0; font.pixelSize: 16
            // Keep the full line for wrapping. In reading mode only hit the
            // printed run on this line, including a small margin at its ends.
            containmentMask: form.editing ? null : printedTitles
            QtObject {
                id: printedTitles
                function contains(point: point): bool {
                    const caret = aliases.positionToRectangle(aliases.positionAt(point.x, point.y))
                    return point.y >= caret.y && point.y < caret.y+caret.height &&
                           Math.abs(point.x-caret.x) <= aliases.font.pixelSize/2+2
                }
            }
        }
    }
}

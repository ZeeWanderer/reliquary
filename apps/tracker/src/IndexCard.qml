pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic
import QtQuick.Layouts

FocusScope {
    id: board
    readonly property var marksFinish: Window.window?.marksFinish ?? Materials.builtin("classic").marks
    readonly property var paperFinish: Window.window?.paperFinish ?? Materials.builtin("classic").paper
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    required property var ui
    readonly property var drawer: ui.drawer
    readonly property var drafts: drawer.drafts
    property var card: ({})
    property string key: ""
    property bool changing: false
    property bool keepFocusAfterSave: false
    readonly property bool hasCard: !!card.id
    readonly property bool editing: form.editing || partsEditor.opened
    readonly property bool modified: form.modified || partsEditor.modified
    Item { id: paperFocus }
    function focusPaper() { paperFocus.forceActiveFocus() }
    function home() { detailScroll.home() }
    readonly property bool atTop: detailScroll.offset <= 0

    // Keep only one set of controls. Inactive drafts hold raw field values,
    // including invalid input, and the saved card with its original revision.
    Timer { id: capture; interval: 180; onTriggered: board.remember() }
    function queueDraft() {
        if (!changing && editing) capture.restart()
    }
    onModifiedChanged: queueDraft()
    function remember() {
        capture.stop()
        if (!editing || changing || !key) return
        if (!modified) {
            drafts.remove(key)
            ui.updateDraft(key)
            return
        }
        const entry = partsEditor.opened ? partsEditor.snapshot() : form.snapshot()
        entry.card = card
        entry.key = key
        entry.title = (entry.fields.title ?? card.title ?? "").trim() || "Untitled card"
        entry.offset = partsEditor.opened ? partsEditor.offset : detailScroll.offset
        drafts.put(key,entry)
        ui.updateDraft(key)
    }
    function endEdit(keepFocus = false) {
        capture.stop()
        if (partsEditor.opened) partsEditor.close()
        if (form.editing) form.finish(keepFocus)
    }
    // A previously empty clipboard has no scroll range until its first
    // populated layout. Restore the draft after the sheet has been polished.
    property real resumeAt: -1
    Connections {
        // Disconnect from the render thread once the offset has settled.
        target: board.resumeAt >= 0 ? board.ui : null
        function onFrameSwapped() {
            const offset = board.resumeAt
            board.resumeAt = -1
            if (!board.editing || offset<0) return
            if (partsEditor.opened) partsEditor.seek(offset)
            else detailScroll.seek(offset)
        }
    }
    function showCard(draftKey = "") {
        resumeAt = -1
        changing = true
        endEdit()
        const current = drawer.current
        const next = draftKey || current.id || ""
        const entry = next ? drafts.get(next) : {}
        if (next !== key) home()
        key = next
        card = entry.card ?? current
        if (entry.key) {
            if (entry.partsEditor) {
                form.load()
                partsEditor.start(entry)
            } else form.restore(entry)
            resumeAt = entry.offset || 0
        } else form.load()
        changing = false
    }
    function park() {
        if (!editing) return
        if (form.quickProgress) save(true)
        remember()
        changing = true
        endEdit()
        changing = false
    }
    function edit(isNew,kind) {
        if (isNew) {
            park()
            key = drafts.createKey()
            card = {}
        }
        if (!editing) form.begin(isNew,kind)
        else focusPaper()
    }
    function parts() { if (!editing) partsEditor.start() }
    function complete(keepFocus = false) {
        changing = true
        drafts.remove(key)
        endEdit(keepFocus)
        changing = false
        drafts.flush()
        ui.afterDraft()
    }
    function cancel() { complete() }
    function save(quiet = false, keepFocus = false) {
        if (!editing || changing || drawer.busy) return
        remember()
        keepFocusAfterSave = keepFocus
        changing = true
        const accepted = partsEditor.opened ? partsEditor.save() : form.save(quiet)
        changing = false
        if (!accepted) remember()
    }
    function finishProgress(field) {
        if (changing) return
        const owner = key
        Qt.callLater(function() {
            if (board.key !== owner || !form.quick || field.activeFocus || cancelKey.activeFocus || saveKey.activeFocus) return
            if (!form.quickProgress) { form.quick = false; return }
            // Tab can transfer focus directly to another field on the paper.
            const entered = board.activeFocus && board.ui.activeFocusItem?.cursorRectangle !== undefined
            board.save(true,entered)
            if (entered && !board.editing && board.key === owner) form.editing = true
        })
    }
    function saveAll() {
        if (drawer.busy) return
        remember()
        const patches = {}
        for (const id of drafts.keys) {
            const entry = drafts.get(id)
            patches[id] = entry.partsEditor ? entry.fields : form.changes(entry)
        }
        keepFocusAfterSave = false
        changing = true
        drawer.saveAllDrafts(patches)
        changing = false
    }
    function reveal(field) {
        const cursor = field.cursorRectangle
        const top = field.mapToItem(scroll.contentItem,0,cursor.y).y
        const bottom = top + cursor.height
        if (top < detailScroll.offset) detailScroll.seek(top-12)
        else if (bottom > detailScroll.offset+scroll.height) detailScroll.seek(bottom-scroll.height+12)
    }
    Connections {
        target: board.drawer
        function onDraftsSaved(keys) {
            // A save can finish after navigation. Only dismiss the paper
            // that actually committed, never the newly selected one.
            if (board.editing && keys.includes(board.key)) {
                const keep = board.keepFocusAfterSave
                const owner = board.key
                board.complete(keep)
                if (keep && owner === board.key) form.editing = true
            } else if (board.ui.showingDrafts) board.ui.refreshDrafts()
        }
        function onSelectionChanged() {
            if (board.changing || board.ui.showingDrafts || board.ui.filing.picking) return
            if (!board.modified) {
                board.remember()
                board.showCard()
            }
        }
    }
    Component.onCompleted: showCard()
    readonly property int overhang: detailScroll.overhang
    readonly property real paperWidth: width - overhang
    readonly property int inset: paperWidth > 430 ? 39 : 28
    readonly property int rightInset: 24
    readonly property color pen: board.printingFinish.handwriting

    Rectangle { x: 3; y: 30; width: board.paperWidth+2; height: parent.height-24; color: "#540f0902"; radius: 5 }
    Rectangle { x: 1; y: 24; width: board.paperWidth; height: parent.height-22; color: board.paperFinish.stackEdge; radius: 4; rotation: -0.9 }
    Rectangle { x: 0; y: 25; width: board.paperWidth; height: parent.height-24; color: board.paperFinish.stack; radius: 4; rotation: 0.6 }
    Item {
        id: sheet
        y: 20; width: parent.width; height: parent.height-24
        Rectangle {
            objectName: "paperSheet"
            width: board.paperWidth; height: parent.height
            radius: 4; color: board.paperFinish.sheet; border.color: board.paperFinish.rim
            Image { anchors.fill: parent; opacity: board.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
            Rectangle { x: board.inset-16; height: parent.height; width: 1; color: board.marksFinish.margin }
            Rectangle { x: board.inset-13; height: parent.height; width: 1; color: board.marksFinish.marginEdge }
        }
        component Ruling: Item {
            width: board.paperWidth; height: 5
            required property bool lower
            Rectangle { y: parent.lower ? 3 : 0; width: parent.width; height: 2; color: board.marksFinish.rule }
            Rectangle { y: parent.lower ? 0 : 4; width: parent.width; height: 1; color: board.marksFinish.faint }
        }
        Ruling { objectName: "headingRule"; anchors.top: parent.top; anchors.topMargin: 70; lower: false }
        Ruling { objectName: "footerRule"; anchors.bottom: parent.bottom; anchors.bottomMargin: board.ui.filing.showing ? 64 : parent.height-page.y-page.height-5; lower: true; visible: page.visible || board.ui.filing.showing }
        Loader {
            id: folderPage
            anchors.fill: parent
            // Keep the sheet's owner alive until the old delegate is unloaded.
            readonly property var owner: board.ui.filing.showing && !board.ui.filing.picking ? board.ui.filing.current : null
            property var presented
            function present() {
                if (owner) presented = owner
                sourceComponent = board.ui.filing.picking ? folderForm : owner ? folderLedger : null
                if (!owner) presented = null
            }
            onOwnerChanged: present()
            Connections {
                target: board.ui.filing
                function onPickingChanged() { folderPage.present() }
            }
        }
        Component {
            id: folderForm
            FolderForm {
                filing: board.ui.filing
                inset: board.inset; endMargin: board.rightInset+board.overhang
            }
        }
        Component {
            id: folderLedger
            FolderLedger {
                book: folderPage.presented
                inset: board.inset; endMargin: board.rightInset+board.overhang
            }
        }
        Item {
            anchors.fill: parent; visible: !board.ui.filing.showing
            RowLayout {
                x: board.inset; width: board.paperWidth-x-board.rightInset; y: 34
                readonly property var folder: board.ui.filing.current
                readonly property bool navigating: !!folder?.member && !board.editing && !board.ui.filing.showing
                id: heading
                PaperAction {
                    objectName: "returnToFolder"; text: "‹  Folder"
                    visible: heading.navigating; treatment: PaperAction.Label
                    onClicked: heading.folder.cover()
                }
                AbstractButton {
                    visible: !heading.navigating
                    objectName: "cardType"
                    enabled: form.creating
                    implicitWidth: kindLabel.implicitWidth+6; implicitHeight: 28
                    text: board.hasCard || form.creating ? form.kind : "Index"
                    contentItem: Ink {
                        id: kindLabel
                        text: (board.hasCard || form.creating ? form.kind : "Index") + (form.creating ? " ▾" : "")
                        caps: true; font.pixelSize: 13; color: board.ui.tint(form.kind)
                    }
                    onClicked: types.toggle()
                    PaperMenu {
                        id: types; objectName: "cardTypes"; width: 158; y: parent.height
                        Repeater {
                            model: ["novel","manga","anime","series","movie"]
                            PaperItem {
                                required property string modelData
                                text: modelData.charAt(0).toUpperCase()+modelData.slice(1)
                                marked: form.kind === modelData
                                onTriggered: form.chooseType(modelData)
                            }
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                Loader {
                    active: heading.navigating
                    sourceComponent: FolderNavigation { book: heading.folder }
                }
                Ink { visible: !heading.navigating; mono: true; font.pixelSize: 13; color: board.printingFinish.section
                    text: partsEditor.opened ? "PARTS" : form.creating ? "NEW" : form.editing ? "DRAFT" : board.card.archived ? "ARCHIVED" :
                          board.ui.demo && board.hasCard ? "SAMPLE" : board.hasCard ? "№ "+board.card.id.substring(0,6).toUpperCase() : "" }
            }

            Item {
                id: page
                anchors { top: parent.top; topMargin: 75; left: parent.left; right: parent.right; bottom: feedback.visible ? feedback.top : actions.top; bottomMargin: 15 }
                visible: board.hasCard || form.creating
                ScrollPane {
                    id: detailScroll
                    objectName: "detailScroll"
                    onOffsetChanged: board.queueDraft()
                    frame: ScrollPane.Sheet; paperInset: board.rightInset
                    view: scroll; anchors.fill: parent; visible: !partsEditor.opened
                    Flickable {
                        id: scroll
                        anchors.fill: parent; pixelAligned: false; flickableDirection: Flickable.VerticalFlick
                        clip: true; contentHeight: form.height+34; boundsBehavior: Flickable.StopAtBounds
                        onContentHeightChanged: {
                            const field = board.ui.activeFocusItem
                            if (form.editing && board.activeFocus && field && field.cursorRectangle !== undefined) form.reveal(field)
                        }
                        CardEditor { id: form; paper: board; x: board.inset; width: parent.width-x; y: 17 }
                    }
                }
                PartsEditor {
                    id: partsEditor; ui: board.ui; card: board.card
                    paperInset: board.rightInset
                    onEdited: {
                        if (opened && !board.changing) board.ui.keepEditing()
                        board.queueDraft()
                    }
                    anchors.fill: parent; anchors.leftMargin: board.inset
                }
            }
            Ink {
                id: feedback; objectName: "draftError"
                anchors { bottom: actions.top; bottomMargin: 10; left: actions.left; right: actions.right }
                visible: text.length > 0
                text: form.errorMessage
                color: board.printingFinish.alert; font.bold: true; font.pixelSize: 14; wrapMode: Text.Wrap
            }
            RowLayout {
                id: actions; visible: board.hasCard || form.creating
                anchors { bottom: parent.bottom; bottomMargin: 19; left: parent.left; leftMargin: board.inset; right: parent.right; rightMargin: 25+board.overhang }
                Item { Layout.fillWidth: true }
                PaperAction {
                    id: cancelKey
                    text: board.editing ? "Cancel" : "Archive"
                    visible: board.editing || !board.card.archived
                    enabled: !board.drawer.busy; treatment: PaperAction.Label; size: 13
                    onClicked: {
                        if (board.editing) board.cancel()
                        else if (board.ui.acceptAction(this,board.card.id)) board.drawer.edit({archived:!board.card.archived},false)
                    }
                }
                PaperAction {
                    id: saveKey
                    text: board.editing ? (partsEditor.opened ? "Save parts" : "Save card") : board.card.archived ? "Restore" : "Edit card"
                    enabled: !board.drawer.busy
                    treatment: PaperAction.Primary; implicitWidth: 110; implicitHeight: 37
                    onClicked: {
                        if (board.editing) board.save()
                        else if (!board.card.archived) board.edit(false,"")
                        else if (board.ui.acceptAction(this,board.card.id)) board.drawer.edit({archived:false},false)
                    }
                }
            }
            Ink {
                visible: !board.hasCard && !form.creating; anchors.centerIn: parent; anchors.horizontalCenterOffset: -board.overhang/2; text: "Select a card to inspect it."
                font.pixelSize: 19; serif: true; color: board.printingFinish.note
            }
        }
    }

    // Steel spring clip and folded brass lip.
    Item {
        x: (board.paperWidth-width)/2; width: 115; height: 59
        Rectangle { x: 2; y: 6; width: 113; height: 51; radius: 6; color: "#65301e12" }
        Rectangle {
            x: 22; y: 0; width: 71; height: 26; radius: 8; border.color: "#45290d"
            gradient: Gradient {
                GradientStop { position: 0; color: "#fff0b1" }
                GradientStop { position: 0.21; color: "#c89955" }
                GradientStop { position: 1; color: "#5a3b19" }
            }
        }
        Rectangle {
            y: 10; width: parent.width; height: 42; radius: 5; border.color: "#52381d"
            gradient: Gradient {
                GradientStop { position: 0; color: "#aa793c" }
                GradientStop { position: 0.08; color: "#fff0c4" }
                GradientStop { position: 0.3; color: "#e8c588" }
                GradientStop { position: 0.64; color: "#bc8d4a" }
                GradientStop { position: 0.85; color: "#855623" }
                GradientStop { position: 0.92; color: "#fff2b2" }
                GradientStop { position: 1; color: "#755129" }
            }
            Image { anchors.fill: parent; source: "qrc:/materials/steel.png"; fillMode: Image.Tile }
            Repeater {
                model: 3
                Rectangle { required property int index; x: 21; y: 12+index*5; width: parent.width-42; height: 2; color: "#85542d"; radius: 1
                    Rectangle { width: parent.width; y: 2; height: 1; color: "#f6da9f" }
                }
            }
        }
    }

}

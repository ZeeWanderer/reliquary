pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Dialogs as Native

FloatingPanel {
    id: panel
    required property Assignments origin
    signal finish(string action)
    readonly property Session session: origin.session
    readonly property var host: session.host
    readonly property var kinds: ["app", "file", "folder", "web"]
    readonly property var captions: ["Application", "File", "Folder", "Web page"]
    property var book: ({})
    readonly property var entries: book.entries ?? ({})
    property bool forMacro: false
    property var destination: null
    readonly property bool attached: forMacro || origin.owns(destination)
    readonly property string detachedHint: "The original assignment is unavailable. You can still save shortcuts. Reopen Assignments to link one."
    property string previous: ""
    property string chosen: ""
    property bool changed: false
    property string selected: ""
    property string pending: ""
    property string issue: ""
    property int checking: 0
    onDraftChanged: checking = 0
    onPickingChanged: if (picking) checking = 0
    onClosed: checking = 0
    Connections {
        target: panel.host
        function onShortcutChecked(ticket, error) {
            if (ticket !== panel.checking || !panel.visible || !panel.editing) return;
            panel.checking = 0;
            if (error) panel.issue = error;
            else panel.commit(false);
        }
    }
    property bool editing: false
    readonly property bool picking: chooseFile.visible || chooseFolder.visible
    property bool creating: false
    property int category: 0
    property var argumentsList: []
    readonly property var entry: ids.includes(selected) ? entries[selected] : undefined
    readonly property var controls: creating ? [] : book.uses?.[selected] ?? []
    readonly property var macroSites: creating ? [] : book.macroUses?.[selected] ?? []
    readonly property var sites: [...controls, ...macroSites]
    readonly property bool linked: !forMacro && attached && origin.action(origin.slot, origin.shifted) === "launch:" + selected
    readonly property bool sameStep: forMacro && previous === "launch:" + selected
    readonly property var draft: ({name:title.text.trim(), target:path.text, kind:kinds[category],
                                    arguments:category === 0 ? argumentsList : []})
    readonly property bool dirty: picking || modified
    readonly property bool modified: editing && (creating ? !!(title.text || path.text || argumentsList.length) :
        (draft.name !== entry?.name || draft.kind !== entry?.kind || draft.target !== entry?.target ||
         JSON.stringify(draft.arguments) !== JSON.stringify(entry?.arguments)))
    readonly property string term: search.text.trim().toLowerCase()
    readonly property var ids: Object.keys(entries).filter(id => {
        const item = entries[id];
        return item.name.toLowerCase().includes(term) || item.target.toLowerCase().includes(term);
    }).sort((a, b) => entries[a].name.localeCompare(entries[b].name))
    // The field's textChanged can run before ids reflects the new query.
    // Reconcile against the same model that supplies the visible rows.
    onIdsChanged: {
        if (!visible || editing || confirm) return;
        if (!ids.includes(selected)) pick(ids[0] ?? "");
        rail.resetPosition();
        Qt.callLater(revealSelection);
    }
    readonly property bool confirm: pending !== ""
    readonly property bool canAssign: !editing && !confirm && attached && !!entry && !linked
    readonly property string saveBlock: !editing ? "Choose New shortcut or edit a shortcut first."
        : checking ? "Checking the target…"
        : picking ? "Finish choosing a file or folder."
        : confirm ? "Finish the current review first."
        : !draft.name ? "Enter a shortcut name."
        : !draft.target ? (category === 3 ? "Enter a web address." : "Choose a target for this shortcut.")
        : !modified ? "This shortcut has no changes." : ""
    onConfirmChanged: if (confirm) leave.forceActiveFocus(Qt.TabFocusReason)
    readonly property bool discard: pending === "discard" || pending === "macro" || pending === "quit" || pending === "close"
    readonly property string status: {
        if (issue || book.error) return issue || book.error;
        if (checking) return "Checking the target…";
        if (discard) return "Discard your unsaved shortcut changes?";
        if (pending === "delete") return "Delete “" + entry?.name + "”?" +
            (controls.length ? " Direct controls reset." : "") +
            (macroSites.length || sameStep ? " Macros stop until you repair or remove the step." :
             !sites.length ? " No controls or macros are linked." : "");
        if (pending === "update") return "Update “" + draft.name + "” for " + count + "? All links will use the new shortcut.";
        if (!attached) return detachedHint;
        if (editing) return category === 0 ? "Choose a trusted program. Each row is one argument, including spaces. Saving a shortcut does not run it."
            : category === 3 ? "Enter an HTTP or HTTPS address. It will open in your default browser."
            : "The selected " + captions[category].toLowerCase() + " will open in its default application.";
        if (!entry) return "Use New shortcut to add an application, document, folder or web page.";
        if (forMacro) return (previous && !entries[previous.slice(7)] ? "Choose a replacement for the missing shortcut." :
            "The macro will open this target without waiting for it to take focus.") +
            " Shortcut edits are saved globally even if you discard the macro.";
        if (linked) return "Already assigned to this control. Editing this shortcut changes it for every linked control and macro.";
        return "Assign to " + destination.slotLabel + (destination.shifted ? " on G-Shift" : "") + " in " + destination.owner +
            ". All profiles can use the same shortcut.";
    }
    readonly property string count: [
        controls.length ? controls.length + (controls.length === 1 ? " linked control" : " linked controls") : "",
        macroSites.length ? macroSites.length + (macroSites.length === 1 ? " macro" : " macros") : ""
    ].filter(Boolean).join(" and ") || "No links"
    function reference(site) {
        if (!site.kind)
            return host.titles[site.profile] + "   ·   " + site.device + "   ·   " + session.title(site.key.split("/")[1]);
        const slot = site.kind === "slot" ? "   ·   " + site.device + "   ·   " + session.title(site.key.split("/")[1]) :
            site.kind === "shared" ? "   ·   Shared" : "";
        return site.name + "   ·   " + site.owner + slot;
    }
    function pick(id) {
        checking = 0;
        pending = issue = "";
        editing = creating = false;
        selected = id;
        title.text = entry?.name ?? "";
        path.text = entry?.target ?? "";
        category = entry ? kinds.indexOf(entry.kind) : 0;
        argumentsList = entry?.arguments?.slice() ?? [];
        links.resetPosition();
    }
    function revealSelection() {
        const index = ids.indexOf(selected);
        if (index >= 0) rows.positionViewAtIndex(index, ListView.Contain);
    }
    function reload(id) {
        editing = creating = false;
        pending = issue = "";
        book = host.shortcuts();
        search.clear();
        pick(id in entries ? id : ids[0] ?? "");
        Qt.callLater(revealSelection);
    }
    function start(step = null) {
        forMacro = step !== null;
        destination = forMacro ? null : origin.captureDestination();
        previous = step ?? "";
        chosen = "";
        changed = false;
        const action = forMacro ? previous : origin.action(origin.slot, origin.shifted);
        reload(typeof action === "string" && action.startsWith("launch:") ? action.slice(7) : "");
        open();
        search.forceActiveFocus();
    }
    function edit(fresh) {
        issue = "";
        creating = fresh;
        if (fresh) {
            title.clear();
            path.clear();
            category = 0;
            argumentsList = [];
        }
        editing = true;
        title.forceActiveFocus();
        title.selectAll();
    }
    function browse(file) {
        if (!visible || !editing || confirm || category === 3) return;
        const value = host.localFile(file);
        if (!value) {
            issue = "Choose a local path.";
            browseKey.forceActiveFocus(Qt.PopupFocusReason);
            return;
        }
        issue = "";
        path.text = value;
        if (!title.text.trim()) {
            const base = value.split("/").pop();
            const dot = base.lastIndexOf(".");
            title.text = (category !== 2 && dot > 0 ? base.slice(0, dot) : base).trim().slice(0, title.maximumLength);
        }
        path.forceActiveFocus(Qt.PopupFocusReason);
    }
    function stay() {
        const fromDelete = pending === "delete";
        pending = "";
        if (fromDelete) deleteKey.forceActiveFocus(Qt.PopupFocusReason);
        else title.forceActiveFocus(Qt.PopupFocusReason);
    }
    function cancel(action = "") {
        checking = 0;
        if (picking) return;
        issue = "";
        if (dirty && (action || !discard)) {
            pending = action || "discard";
            return;
        }
        const leaving = action || pending;
        pick(selected);
        if (leaving === "quit" || leaving === "close" || leaving === "macro") {
            close();
            finish(leaving);
        }
    }
    function save(removing) {
        if (picking || checking) return;
        issue = "";
        if (!confirm && (removing || sites.length)) {
            pending = removing ? "delete" : "update";
            return;
        }
        pending = "";
        if (!removing) {
            const ticket = host.checkShortcut(draft);
            if (ticket < 0) {
                issue = "File service busy. Try again.";
                return;
            }
            if (ticket) {
                checking = ticket;
                return;
            }
        }
        commit(removing);
    }
    function commit(removing) {
        const result = host.updateShortcut(book, creating ? "" : selected, removing ? {} : draft);
        if (result.error) {
            issue = result.error;
            return;
        }
        changed = true;
        session.libraryChanged(removing ? "launch:" + selected : null);
        reload(removing ? "" : result.id);
    }
    function assign() {
        if (!canAssign) return;
        if (forMacro) {
            chosen = "launch:" + selected;
            close();
            return;
        }
        if (origin.assignTo(destination, "launch:" + selected)) close();
        else issue = host.error || "The shortcut changed. Reopen Launch shortcuts to review it.";
    }
    function modify(index, value) {
        const copy = argumentsList.slice();
        if (value === undefined)
            copy.splice(index, 1);
        else
            copy[index] = value;
        argumentsList = copy;
    }
    function addArgument() {
        modify(argumentsList.length, "");
        Qt.callLater(() => {
            scroll.interrupt();
            args.positionViewAtEnd();
            args.itemAtIndex(args.count - 1)?.field.forceActiveFocus();
        });
    }
    width: 864
    height: 512
    closePolicy: editing || confirm ? C.Popup.NoAutoClose : C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside
    Shortcut {
        sequence: "Escape"
        enabled: panel.visible && (panel.editing || panel.confirm) && !panel.picking
        onActivated: {
            if (panel.confirm) panel.stay();
            else panel.cancel();
        }
    }
    Connections {
        target: panel.origin
        // A shortcut belongs to the global library. Losing the parent
        // invalidates a direct assignment, not the edit or a macro step.
        function onClosed() {
            if (!panel.forMacro && !panel.editing && !panel.confirm)
                panel.close();
        }
    }
    Native.FileDialog {
        id: chooseFile
        objectName: "shortcutFile"
        parentWindow: panel.parent.Window.window
        title: panel.category === 0 ? "Choose a program" : "Choose a document"
        onAccepted: panel.browse(selectedFile)
        onRejected: browseKey.forceActiveFocus(Qt.PopupFocusReason)
    }
    Native.FolderDialog {
        id: chooseFolder
        objectName: "shortcutFolder"
        parentWindow: panel.parent.Window.window
        title: "Choose a folder"
        onAccepted: panel.browse(selectedFolder)
        onRejected: browseKey.forceActiveFocus(Qt.PopupFocusReason)
    }
    component Field: C.TextField {
        height: 38
        font.family: "Lato"
        font.pixelSize: 15
        leftPadding: 10
        selectByMouse: true
        color: "#bcf4e6"
        placeholderTextColor: "#90bcb4"
        background: Well { radius: 5; base: "#112529" }
    }
    contentItem: Item {
        Ink {
            width: 566
            height: 38
            display: true
            font.pixelSize: 18
            text: "Launch shortcuts   /   " + (panel.forMacro ? (panel.previous ? "Edit macro step" : "Insert macro step") :
                (panel.destination?.slotLabel ?? "") + (panel.destination?.shifted ? "   G-Shift" : ""))
        }
        Cap {
            x: 682
            width: 154
            height: 38
            objectName: "newShortcut"
            text: "New shortcut…"
            enabled: !panel.editing && !panel.confirm && !panel.book.error
            hint: "Make a shortcut available across all profiles."
            onClicked: panel.edit(true)
        }
        Field {
            id: search
            y: 51
            width: 299
            objectName: "shortcutSearch"
            placeholderText: "Find a name or target"
            enabled: !panel.editing && !panel.confirm
        }
        Well {
            y: 98
            width: 299
            height: 303
            base: "#142328"
            enabled: !panel.editing && !panel.confirm
            Ink {
                anchors.centerIn: parent
                visible: !rows.count
                text: panel.book.error ? "Unavailable" : search.text ? "No matches" : "No shortcuts yet"
            }
            ListView {
                id: rows
                objectName: "shortcutList"
                anchors.fill: parent
                anchors.margins: 7
                model: panel.ids
                spacing: 4
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                delegate: Cap {
                    id: row
                    required property string modelData
                    required property int index
                    readonly property var item: panel.entries[modelData]
                    objectName: "shortcutRow_" + index
                    width: rows.width - rail.gutter
                    height: 51
                    text: item?.name ?? ""
                    latched: modelData === panel.selected && !panel.creating
                    hint: text + "   ·   " + (item?.target ?? "")
                    onClicked: panel.pick(modelData)
                    contentItem: Column {
                        Ink { width: parent.width - 20; x: 10; height: 23; color: row.ink; text: row.text }
                        Ink {
                            x: 10
                            width: parent.width - 20
                            height: 18
                            color: row.ivory ? "#3e464b" : "#badad9"
                            font.pixelSize: 12
                            text: row.item ? panel.captions[panel.kinds.indexOf(row.item.kind)] + "   ·   " +
                                ((panel.book.uses?.[row.modelData]?.length ?? 0) +
                                (panel.book.macroUses?.[row.modelData]?.length ?? 0)) + " linked" : ""
                        }
                    }
                }
            }
            ListScroll { id: rail; view: rows }
        }
        Ink {
            x: 314
            y: 51
            width: 522
            height: 350
            horizontalAlignment: Text.AlignHCenter
            visible: !panel.editing && !panel.entry
            text: panel.book.error ? "Shortcuts unavailable" : search.text ? "Try another search" : "Applications, files, folders and web pages"
        }
        Item {
            x: 314
            y: 51
            width: 522
            height: 350
            visible: !!panel.entry && (!panel.editing || panel.pending === "update")
            Ink {
                width: parent.width
                height: 38
                display: true
                font.pixelSize: 17
                text: panel.entry ? (panel.pending === "update" ? panel.draft.name : panel.entry.name) : "Select a shortcut"
            }
            Well {
                y: 47
                width: parent.width
                height: 76
                base: "#142328"
                Ink {
                    id: targetText
                    x: 10
                    y: 4
                    width: parent.width - 20
                    height: 38
                    font.pixelSize: 14
                    maximumLineCount: 2
                    wrapMode: Text.WrapAnywhere
                    text: panel.pending === "update" ? panel.draft.target : panel.entry?.target ?? ""
                    Help { text: parent.text }
                }
                Ink {
                    x: 10
                    y: 43
                    width: parent.width - 20
                    height: 28
                    color: "#a9c2c2"
                    font.pixelSize: 13
                    readonly property var values: panel.pending === "update" ? panel.draft.arguments : panel.entry?.arguments ?? []
                    text: values.length ? values.map(a => JSON.stringify(a)).join("   ") : panel.entry?.kind === "app" ? "No arguments" : ""
                    Help { text: parent.text }
                }
            }
            Well {
                y: 132
                width: parent.width
                height: 170
                base: "#142328"
                Ink { x: 12; height: 32; stamp: true; text: panel.count; visible: !!refs.count }
                Ink { anchors.centerIn: parent; visible: !refs.count; text: "No linked controls or macros" }
                ListView {
                    id: refs
                    objectName: "shortcutUses"
                    anchors.fill: parent
                    anchors.margins: 8
                    anchors.topMargin: 32
                    model: panel.sites
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Ink {
                        required property int index
                        required property var modelData
                        objectName: "shortcutUsage_" + index
                        x: 4
                        width: refs.width - links.gutter - 8
                        height: 31
                        display: !!modelData.kind
                        font.family: "Lato"
                        text: panel.reference(modelData)
                        Help { text: parent.text }
                    }
                }
                ListScroll { id: links; view: refs }
            }
            Row {
                y: 311
                spacing: 8
                enabled: !!panel.entry && !panel.confirm
                Cap {
                    width: 257
                    height: 39
                    text: "Edit shortcut…"
                    objectName: "editShortcut"
                    showHint: !panel.confirm
                    hint: enabled ? "Edit this shortcut for every linked control and macro." : "Select a shortcut to edit."
                    onClicked: panel.edit(false)
                }
                Cap {
                    id: deleteKey
                    width: 257
                    height: 39
                    text: "Delete…"
                    objectName: "deleteShortcut"
                    showHint: !panel.confirm
                    hint: enabled ? "Review links before deleting this shortcut." : "Select a shortcut to delete."
                    onClicked: panel.save(true)
                }
            }
        }
        Item {
            x: 314
            y: 51
            width: 522
            height: 350
            visible: panel.editing && panel.pending !== "update"
            enabled: !panel.confirm
            Field {
                id: title
                width: 352
                maximumLength: 30
                placeholderText: "Shortcut name"
                objectName: "shortcutName"
                onTextEdited: panel.issue = ""
            }
            Choice {
                x: 360
                width: 162
                height: 38
                labels: panel.captions
                current: panel.category
                objectName: "shortcutKind"
                onChosen: index => { panel.category = index; panel.issue = ""; }
            }
            Field {
                id: path
                y: 47
                width: panel.category === 3 ? parent.width : 402
                objectName: "shortcutTarget"
                placeholderText: panel.category === 3 ? "https://…" : "Absolute path"
                onTextEdited: panel.issue = ""
            }
            Cap {
                id: browseKey
                objectName: "browseShortcut"
                x: 410
                y: 47
                width: 112
                height: 38
                visible: panel.category !== 3
                text: "Browse…"
                hint: "Choose a local " + panel.captions[panel.category].toLowerCase() + "."
                onClicked: panel.category === 2 ? chooseFolder.open() : chooseFile.open()
            }
            Ink {
                visible: panel.category === 0
                y: 95
                height: 38
                stamp: true
                text: "Arguments  /  " + panel.argumentsList.length
            }
            Cap {
                x: 373
                y: 95
                width: 149
                height: 38
                visible: panel.category === 0
                text: "Add argument"
                objectName: "addArgument"
                onClicked: panel.addArgument()
            }
            Well {
                y: 142
                width: parent.width
                height: 208
                visible: panel.category === 0
                base: "#142328"
                Ink { anchors.centerIn: parent; visible: !args.count; text: "No arguments" }
                ListView {
                    id: args
                    objectName: "shortcutArguments"
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 6
                    clip: true
                    model: panel.argumentsList.length
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Item {
                        id: arg
                        required property int index
                        readonly property alias field: argument
                        width: args.width - scroll.gutter
                        height: 38
                        Field {
                            id: argument
                            objectName: "argument_" + arg.index
                            width: parent.width - 96
                            maximumLength: 128
                            placeholderText: "Empty argument"
                            text: panel.argumentsList[arg.index] ?? ""
                            onTextEdited: panel.modify(arg.index, text)
                        }
                        Cap {
                            anchors.right: parent.right
                            width: 88
                            height: 38
                            text: "Remove"
                            objectName: "removeArgument_" + arg.index
                            hint: "Remove argument " + (arg.index + 1) + "."
                            onClicked: panel.modify(arg.index, undefined)
                        }
                    }
                }
                ListScroll { id: scroll; view: args }
            }
        }
        Well {
            y: 412
            width: 470
            height: 70
            base: "#141e23"
            Ink {
                x: 12
                width: parent.width - 24
                height: parent.height
                font.pixelSize: 14
                maximumLineCount: 3
                wrapMode: Text.WordWrap
                text: panel.status
                objectName: "shortcutStatus"
                Help { text: parent.truncated ? parent.text : "" }
                color: panel.issue || panel.book.error || panel.confirm ? "#ffbe87" : "#c1dfd8"
            }
        }
        Cap {
            x: 480
            y: 412
            width: 174
            height: 35
            objectName: "saveShortcut"
            text: "Save shortcut"
            enabled: !panel.saveBlock
            ivory: enabled
            hint: panel.saveBlock || "Save the local shortcut. Assign it separately."
            onClicked: panel.save(false)
        }
        Cap {
            x: 662
            y: 412
            width: 174
            height: 35
            objectName: "assignShortcut"
            text: panel.editing ? (panel.forMacro ? "Insert step" : "Assign") : panel.forMacro ?
                (panel.sameStep ? "Keep shortcut" : panel.previous ? "Replace shortcut" : "Insert step") :
                panel.linked ? "Already assigned" : "Assign to " + (panel.destination?.slotLabel ?? "")
            showHint: !panel.confirm
            hint: panel.editing ? "Save or cancel this edit first." : !panel.attached ? panel.detachedHint
                : !panel.entry ? "Choose a shortcut first." : text
            enabled: panel.canAssign
            ivory: enabled
            onClicked: panel.assign()
        }
        Cap {
            x: 480
            y: 450
            width: 174
            height: 34
            objectName: "confirmShortcut"
            visible: panel.confirm
            orange: true
            text: panel.discard ? "Discard" : panel.pending === "delete" ? "Confirm delete" : "Update linked"
            property string armed: ""
            onPressed: armed = panel.pending
            onCanceled: armed = ""
            onClicked: {
                if (!armed || armed !== panel.pending) return;
                if (panel.discard) panel.cancel();
                else panel.save(panel.pending === "delete");
            }
        }
        Cap {
            id: leave
            x: 662
            y: 450
            width: 174
            height: 34
            objectName: panel.editing || panel.confirm ? "cancelShortcut" : "closeShortcuts"
            text: panel.discard ? "Keep editing" : panel.editing || panel.confirm ? "Cancel" : panel.forMacro ? "Back to macro" : "Done"
            onClicked: {
                if (panel.confirm) panel.stay();
                else if (panel.editing) panel.cancel();
                else panel.close();
            }
        }
    }
}

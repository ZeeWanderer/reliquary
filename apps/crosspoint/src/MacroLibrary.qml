pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

FloatingPanel {
    id: panel
    required property Assignments origin
    readonly property Session session: origin.session
    readonly property var host: session.host
    readonly property int profile: origin.profileIndex
    signal edit(string id)
    property var book: ({})
    property string selection: ""
    property string issue: ""
    property string pending: ""
    property var bindingTarget: null
    readonly property bool attached: origin.owns(bindingTarget)
    property string copyOwner: ""
    readonly property int destination: host.titles.indexOf(copyOwner)
    function selectDestination(index) {
        issue = "";
        copyOwner = host.titles[index] ?? "";
    }
    readonly property bool copying: pending === "copy"
    readonly property bool removing: pending === "delete"
    readonly property var entries: book.entries ?? ({})
    // Filtering can hide a choice. Never substitute a different source or
    // destination while the user types, even when only one match remains.
    readonly property bool selectedVisible: !!selection && visibleIds.includes(selection)
    readonly property var item: selectedVisible ? entries[selection] : undefined
    readonly property var sites: selectedVisible ? (book.uses?.[selection] ?? []) : []
    readonly property var link: ({type:"macroLink", library:book.library, id:selection})
    readonly property var assigned: origin.action(origin.slot, origin.shifted)
    readonly property var visibleIds: Object.keys(entries).filter(id =>
        entries[id].name.toLowerCase().includes(search.text.trim().toLowerCase()))
        .sort((a, b) => entries[a].name.localeCompare(entries[b].name))
    readonly property var targets: host.titles.map((_, i) => i).filter(i =>
        (i <= host.desktop || session.variants[i]?.owner === i) &&
        host.titles[i].toLowerCase().includes(filter.text.trim().toLowerCase()))
    readonly property string message: {
        if (book.error) return book.error;
        if (selection && !selectedVisible)
            return "Selection hidden. Choose a macro or clear the search to return to “" + (entries[selection]?.name ?? "") + "”.";
        if (copying && destination >= 0 && !targets.includes(destination))
            return "Destination hidden. Choose an application or clear the search to return to " + copyOwner + ".";
        if (issue) return issue;
        if (copying && !title.text.trim()) return "Enter a name for the copy.";
        if (removing && item) return sites.length ? "Delete “" + item.name + "” and reset " + sites.length +
            " linked control" + (sites.length === 1 ? "" : "s") + " to their original actions? Use Keep copy first for any you want to preserve."
            : "Delete “" + item.name + "”? No controls are linked.";
        if (copying) return destination < 0 ? "Choose an application for this copy." :
            "Create an independent macro in " + copyOwner + ". Its controls stay as they are.";
        if (!item) return "Create a macro here to use it on several controls or profiles.";
        if (session.equal(assigned, link)) return "Already linked to this control. Keep copy detaches one control without changing the steps.";
        return "Link to " + origin.slotLabel + (origin.shifted ? " on G-Shift" : "") + " in " + origin.owner +
            ". Edits here reach all linked controls, including those behind a panel lock.";
    }
    function mode(entry) {
        return ({once:"Once", repeat:"Repeat while held", toggle:"Toggle", sequence:"Sequence"})[entry.mode];
    }
    function choose(id) {
        pending = issue = "";
        selection = id;
        bar.resetPosition();
    }
    function reload(id) {
        pending = issue = "";
        book = host.macros(profile);
        search.clear();
        choose(id in entries ? id : visibleIds[0] ?? "");
        Qt.callLater(revealSelection);
    }
    function revealSelection() {
        const index = visibleIds.indexOf(selection);
        if (index >= 0) rows.positionViewAtIndex(index, ListView.Contain);
    }
    function revealDestination() {
        const index = targets.indexOf(destination);
        if (index >= 0) locations.positionViewAtIndex(index, ListView.Contain);
    }
    function start() {
        bindingTarget = origin.captureDestination();
        reload(assigned?.type === "macroLink" ? assigned.id : "");
        open();
        search.forceActiveFocus();
    }
    function copy() {
        issue = "";
        pending = "copy";
        copyOwner = book.owner;
        filter.clear();
        Qt.callLater(revealDestination);
        title.text = item.name.slice(0, 59).trim() + " Copy";
        title.forceActiveFocus();
        title.selectAll();
    }
    function saveCopy() {
        if (!item || destination < 0 || !targets.includes(destination)) return;
        const target = host.macros(destination);
        const result = host.updateMacro(destination, target, "", Object.assign({}, item, {name:title.text.trim()}));
        if (result.error) {
            issue = result.error;
            return;
        }
        if (!attached) {
            close();
            return;
        }
        const local = target.owner === book.owner;
        reload(local ? result.id : selection);
        issue = "Copied to " + host.titles[destination] + ".";
    }
    function remove() {
        if (!attached || !item) return;
        if (!removing) {
            issue = "";
            pending = "delete";
            return;
        }
        const result = host.updateMacro(profile, book, selection, {});
        if (result.error) {
            pending = "";
            issue = result.error;
            return;
        }
        session.libraryChanged(link);
        reload("");
    }
    function detach(site) {
        if (!attached) return;
        const result = host.detachMacro(site.profile, site.key, link, item);
        if (result.owner === undefined) {
            issue = "The assignment changed. Reopen Shared macros to review it.";
            return;
        }
        session.rememberEdit(result, null, true);
        reload(selection);
    }
    function assign() {
        if (!attached || !item) return;
        const latest = host.macros(profile);
        if (latest.error || latest.library !== book.library || !latest.entries?.[selection] ||
            !host.sameMacro(latest.entries[selection], item)) {
            reload(selection);
            issue = "The macro changed. Review it before linking.";
            return;
        }
        if (origin.assignTo(bindingTarget, link))
            close();
        else
            issue = host.error || "Cannot link this control. Reopen Shared macros.";
    }
    // An explicit copy has its own destination. Other operations need
    // the original assignment and its library.
    onAttachedChanged: if (visible && !attached && !copying) close()
    closePolicy: copying ? C.Popup.NoAutoClose : C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside
    function cancelCopy() {
        if (attached) choose(selection);
        else close();
    }
    Shortcut {
        sequence: "Escape"
        enabled: panel.visible && panel.copying
        onActivated: panel.cancelCopy()
    }
    width: 834
    height: 491

    component Field: C.TextField {
        height: 38
        color: "#bcf4e6"
        font.family: "Lato"
        font.pixelSize: 15
        leftPadding: 10
        selectByMouse: true
        maximumLength: 80
        placeholderTextColor: "#90bcb4"
        background: Well { radius: 5; base: "#112529" }
    }
    contentItem: Item {
        Ink {
            width: 665
            height: 38
            display: true
            font.pixelSize: 18
            text: "Shared macros  /  " + (panel.book.owner ?? panel.origin.owner)
            Help { text: parent.text }
        }
        Cap {
            x: 679
            width: 127
            height: 38
            text: "New macro…"
            objectName: "newShared"
            enabled: !panel.pending && !panel.book.error
            hint: "Create a reusable macro without assigning a control."
            onClicked: panel.edit("")
        }
        MatchField {
            id: search
            height: 38
            maximumLength: 80
            scroll: rail
            y: 51
            width: 371
            objectName: "sharedSearch"
            placeholderText: "Find a macro"
            enabled: !panel.pending
            onTextChanged: if (!text) Qt.callLater(panel.revealSelection)
            onPicked: id => panel.choose(id)
        }
        Well {
            y: 99
            width: 371
            height: 274
            base: "#142328"
            enabled: !panel.pending
            Ink {
                anchors.centerIn: parent
                visible: !rows.count
                text: panel.book.error ? "Unavailable" : search.text ? "No matching macros" : "No shared macros yet"
            }
            ListView {
                id: rows
                objectName: "sharedList"
                anchors.fill: parent
                anchors.margins: 7
                clip: true
                spacing: 4
                boundsBehavior: Flickable.StopAtBounds
                model: panel.visibleIds
                delegate: Cap {
                    id: row
                    required property string modelData
                    required property int index
                    readonly property var entry: panel.entries[modelData]
                    objectName: "sharedRow_" + index
                    width: rows.width - rail.gutter
                    height: 52
                    text: entry?.name ?? ""
                    latched: modelData === panel.selection
                    hint: text + " · " + (panel.book.uses?.[modelData]?.length ?? 0) + " linked controls"
                    MatchCursor { visible: row.index === search.cursorRow }
                    onClicked: panel.choose(modelData)
                    contentItem: Item {
                        Rectangle {
                            x: 8
                            width: 29
                            height: 29
                            radius: 4
                            border.color: "#70111518"
                            color: row.entry?.color ?? "#91b6b4"
                            anchors.verticalCenter: parent.verticalCenter
                            Ink { anchors.centerIn: parent; text: "M"; color: parent.color.hslLightness > .53 ? "#11191c" : "#ffffff" }
                        }
                        Ink { x: 47; y: 1; width: parent.width - 57; height: 23; text: row.text; color: row.ink }
                        Ink {
                            x: 47
                            y: 23
                            width: parent.width - 57
                            height: 18
                            font.pixelSize: 12
                            text: row.entry ? panel.mode(row.entry) + "   ·   " + (panel.book.uses?.[row.modelData]?.length ?? 0) + " linked" : ""
                            color: row.ivory ? "#3e464b" : "#afdbd8"
                        }
                    }
                }
            }
            ListScroll { id: rail; view: rows }
        }
        Item {
            x: 385
            y: 51
            width: 421
            height: 322
            visible: !panel.copying
            Ink {
                height: 38
                width: parent.width
                display: true
                font.pixelSize: 16
                text: panel.item?.name ?? "Linked controls"
                Help { text: parent.text }
            }
            Well {
                y: 48
                width: parent.width
                height: 225
                base: "#142328"
                Ink {
                    x: 12
                    width: parent.width - 24
                    height: 33
                    stamp: true
                    objectName: "sharedLinkCount"
                    visible: !!panel.item
                    text: "Linked controls   /   " + panel.sites.length
                }
                Ink {
                    anchors.centerIn: parent
                    visible: !refs.count
                    text: panel.item ? "No linked controls" : "Select a macro"
                }
                ListView {
                    id: refs
                    objectName: "sharedUses"
                    anchors.fill: parent
                    anchors.margins: 8
                    anchors.topMargin: 35
                    clip: true
                    spacing: 5
                    model: panel.sites
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Item {
                        id: site
                        required property int index
                        required property var modelData
                        width: refs.width - bar.gutter
                        height: 48
                        readonly property string field: modelData.key.split("/")[1] ?? ""
                        readonly property string label: panel.host.titles[modelData.profile] + "  ·  " + panel.session.title(field)
                        Ink { x: 5; width: parent.width - 128; height: 24; text: site.label }
                        Ink { x: 5; y: 24; width: parent.width - 128; height: 19; text: site.modelData.device; color: "#a9c2c2"; font.pixelSize: 13 }
                        Cap {
                            anchors.right: parent.right
                            width: 117
                            height: 39
                            objectName: "keepMacro_" + site.index
                            enabled: !panel.pending
                            text: "Keep copy"
                            hint: "Detach " + site.label + " on " + site.modelData.device + ". Its current steps stay assigned."
                            onClicked: panel.detach(site.modelData)
                        }
                    }
                }
                ListScroll { id: bar; view: refs }
            }
            Row {
                y: 282
                spacing: 6
                enabled: !!panel.item && !panel.pending
                Cap {
                    objectName: "editShared"
                    showHint: enabled
                    width: 150
                    height: 40
                    text: "Edit shared…"
                    hint: "Edit the name, label or steps for every linked control."
                    onClicked: panel.edit(panel.selection)
                }
                Cap {
                    objectName: "copyShared"
                    showHint: enabled
                    width: 129
                    height: 40
                    text: "Copy to…"
                    hint: "Duplicate here or copy to another application."
                    onClicked: panel.copy()
                }
                Cap {
                    objectName: "deleteShared"
                    showHint: enabled
                    hint: "Review linked controls before deleting this macro."
                    width: 130
                    height: 40
                    text: "Delete…"
                    onClicked: panel.remove()
                }
            }
        }
        Item {
            x: 385
            y: 51
            width: 421
            height: 322
            visible: panel.copying
            Field {
                id: title
                width: parent.width
                maximumLength: 64
                objectName: "sharedCopyName"
                placeholderText: "Name the copy"
            }
            MatchField {
                id: filter
                height: 38
                maximumLength: 80
                scroll: track
                y: 48
                width: parent.width
                placeholderText: "Find a destination application"
                objectName: "sharedDestination"
                onTextChanged: if (!text) Qt.callLater(panel.revealDestination)
                onPicked: index => panel.selectDestination(index)
            }
            Well {
                y: 95
                width: parent.width
                height: 227
                Ink {
                    anchors.centerIn: parent
                    visible: !locations.count
                    text: "No applications found"
                }
                ListView {
                    id: locations
                    objectName: "sharedDestinations"
                    anchors.fill: parent
                    anchors.margins: 7
                    model: panel.targets
                    spacing: 4
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Cap {
                        id: targetRow
                        required property int index
                        required property int modelData
                        MatchCursor { visible: targetRow.index === filter.cursorRow }
                        objectName: "macroDestination_" + modelData
                        width: locations.width - track.gutter
                        height: 39
                        text: panel.host.titles[modelData] ?? ""
                        latched: panel.destination === modelData
                        onClicked: panel.selectDestination(modelData)
                    }
                }
                ListScroll { id: track; view: locations }
            }
        }
        Well {
            y: 385
            width: 565
            height: 78
            base: "#141e23"
            Ink {
                x: 12
                width: parent.width - 24
                height: parent.height
                font.pixelSize: 14
                maximumLineCount: 3
                wrapMode: Text.WordWrap
                text: panel.message
                objectName: "sharedStatus"
                color: panel.issue || panel.book.error || panel.removing ? "#ffbe87" : "#c1dfd8"
            }
        }
        Cap {
            x: 574
            y: 385
            width: 232
            height: 38
            objectName: panel.copying ? "saveMacroCopy" : panel.removing ? "confirmMacroDelete" : "linkMacro"
            showHint: false
            enabled: !!panel.item && (panel.copying ? !!title.text.trim() && panel.targets.includes(panel.destination) :
                panel.removing || !panel.session.equal(panel.link, panel.assigned))
            text: panel.copying ? "Create copy" : panel.removing ? "Confirm delete" :
                panel.session.equal(panel.link, panel.assigned) ? "Already linked" :
                "Link to " + panel.origin.slotLabel
            ivory: enabled && !panel.removing
            orange: panel.removing
            onClicked: panel.copying ? panel.saveCopy() :
                panel.removing ? panel.remove() : panel.assign()
        }
        Cap {
            x: 574
            y: 427
            width: 232
            height: 36
            objectName: panel.pending ? "cancelShared" : "closeShared"
            text: panel.pending ? "Cancel" : "Done"
            onClicked: panel.pending ? panel.cancelCopy() : panel.close()
        }
    }
}

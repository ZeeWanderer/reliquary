pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Dialogs as Native
import Reliquary.Desktop

ToolWindow {
    id: panel
    required property Session session
    readonly property var host: session.host
    readonly property var studio: host.scripts()
    objectName: "scriptWindow"
    minimumWidth: 980
    minimumHeight: 650
    opening: Qt.size(1170, 765)
    role: host.demo ? "" : "scripts"
    caption: "Scripts   /   " + profile
    signal finish(string action)
    property string profile: ""
    property var originalDevice: ({uid:"", name:"", page:-1})
    property var review: ({controls:[], outputs:0, matches:false, macros:[], selection:[]})
    property bool liveView: false
    property var items: []
    property string selected: ""
    property string linked: ""
    property string original: ""
    property string initialName: ""
    property string message: ""
    property bool loaded: false
    property bool failed: false
    property bool help: false
    property string output: ""
    property int errorLine: -1
    property int eventType: 1
    property int number: 1
    property string pending: ""
    property string destination: ""
    property string afterSave: ""
    property string sourceText: ""
    property string workingFile: ""
    property string readingFor: ""
    property bool checkAgain: false
    property bool leaving: false
    component ScriptLayout: SessionSettings {
        category: "layout"
        property real scriptConsole: .39
    }
    Loader {
        id: layout
        active: !panel.host.demo
        sourceComponent: ScriptLayout {}
    }
    property real demoRatio: .39
    readonly property ScriptLayout savedLayout: layout.item as ScriptLayout
    readonly property real consoleRatio: {
        const value = savedLayout?.scriptConsole ?? demoRatio;
        return value > 0 && value < 1 ? value : .39;
    }
    readonly property var current: items.find(item => item.id === selected)
    readonly property var uses: current?.uses ?? []
    readonly property string activeName: !loaded ? (studio.busy ? "Loading…" : "Unavailable")
        : !linked ? "None" : items.find(item => item.id === linked)?.name ?? "Unavailable"
    readonly property bool edited: loaded && (name.text.trim() !== initialName || original !== sourceText)
    readonly property bool picking: importer.visible || exporter.visible
    readonly property bool dirty: visible && (picking || studio.busy || edited)
    readonly property string editBlock: liveView ? "Return to Script to edit."
        : pending ? "Finish the current review first."
        : picking ? "Finish choosing a file first."
        : studio.busy ? "Waiting for the script library."
        : !loaded ? "Reopen the script library to try again."
        : studio.running ? "Stop the simulation to edit scripts." : ""
    readonly property bool editing: !editBlock
    readonly property string saveBlock: editBlock || (!name.text.trim() ? "Give the script a name to save it."
        : selected && !dirty ? "This script is already saved." : "")
    readonly property bool savable: !saveBlock
    readonly property bool bound: selected !== "" && linked === selected
    readonly property string example: "---@type CrosspointHandler\nfunction OnEvent(event, arg, family)\n    if event == \"G_PRESSED\" then\n        OutputLogMessage(\"G%d pressed\\n\", arg)\n        PressKey(\"a\")\n        Sleep(50)\n        ReleaseKey(\"a\")\n    end\nend\n"
    readonly property string reference: `OnEvent(event, arg, family)
PROFILE_ACTIVATED → selected press and release → PROFILE_DEACTIVATED
G_PRESSED / G_RELEASED and M_PRESSED / M_RELEASED use family "kb".
MOUSE_BUTTON_PRESSED / MOUSE_BUTTON_RELEASED use "mouse". To include button 1, call EnablePrimaryMouseButtonEvents(true) during activation.

OutputLogMessage(format, ...)  ·  OutputDebugMessage(format, ...)  ·  ClearLog()
In tests, only Sleep(ms) advances GetRunningTime(). GetDate(format, time) uses UTC.

Simulated state
PressKey, ReleaseKey and PressAndReleaseKey accept names or scan codes.
PressHidKey, ReleaseHidKey and PressAndReleaseHidKey accept HID usages.
PressMouseButton, ReleaseMouseButton, PressAndReleaseMouseButton and IsMouseButtonPressed use one desktop button (1 left, 2 middle, 3 right, 4 back, 5 forward).
IsModifierPressed and IsKeyLockOn read the simulation. Locks start off.
SetMKeyState and GetMKeyState select and read M1–M3.
MoveMouseTo, MoveMouseRelative and MoveMouseToVirtual update GetMousePosition().

Trace only
MoveMouseWheel, PlayMacro, PressMacro, ReleaseMacro and AbortMacro log requests.
Display, lighting, wheel properties, DPI and mouse speed functions are unavailable.

Tests have time, memory and log limits. No file or network access, real input or device changes.

Live access
Each device runs its own saved script. Live access shows the event number for each assigned key or button. Mouse event numbers follow physical positions and can differ from the printed labels.

Use MOUSE_BUTTON_PRESSED and MOUSE_BUTTON_RELEASED to track assigned controls. IsMouseButtonPressed reads only the desktop buttons this script holds. Keyboard, mouse buttons, scrolling and pointer motion each need permission.

GetRunningTime() counts milliseconds during a callback and includes queued Sleep delays. Crosspoint checks the entire callback before sending output. Delays can total up to 30 seconds per callback.

MoveMouseRelative(x, y) sends one relative step. Use integers from −32767 to 32767. Positive values move right and down. Desktop acceleration affects distance. GetMousePosition() and absolute movement are unavailable live.

PlayMacro("Name") taps a selected shared macro. PressMacro and ReleaseMacro hold and release it. Use the exact name. AbortMacro() stops this script’s macro. Enable its outputs separately. Deactivation releases held input and cannot send new commands.`
    function start() {
        if (visible) {
            present(true);
            return;
        }
        profile = session.profile.title;
        originalDevice = session.selectedDevice;
        liveView = false;
        studio.target(originalDevice.uid, originalDevice.page === 1, session.edits);
        loaded = false;
        pending = "";
        items = [];
        linked = selected = "";
        present(true);
        studio.open(profile);
    }
    function report(text, issue = false) {
        failed = issue;
        message = text;
    }
    function draft(id, title, source, unsaved = false) {
        studio.detach();
        workingFile = "";
        refresh.stop();
        checkAgain = false;
        selected = id;
        // Copies and imports have no saved baseline, even if the name is cleared.
        initialName = unsaved ? "" : title;
        original = unsaved ? "" : source;
        name.text = title;
        sourceText = source;
        output = "";
        help = false;
        errorLine = -1;
        report("");
        preview.cursorPosition = 0;
        sourceRail.resetPosition();
    }
    function choose(id) {
        if (id === selected && id) return;
        ask("pick", id);
    }
    function ask(action, to = "") {
        // A resident or parent close can arrive behind a modal chooser.
        // Leave it in charge until its result has been handled.
        if (picking) return;
        if (studio.busy) {
            report("Wait for the script operation to finish.", true);
            return;
        }
        studio.stop();
        destination = to;
        if (action === "delete" || (action === "save" && (uses.some(p => p !== profile) || (bound && review.anyAccess))) ||
            (action === "link" && linked) ||
            (dirty && !["save", "link", "copy", "delete"].includes(action))) {
            pending = action;
            help = false;
            return;
        }
        perform(action, false);
    }
    function keepEditing() {
        destination = "";
        pending = "";
        afterSave = "";
        if (liveView) accessButton.forceActiveFocus();
        else if (!name.text.trim()) name.forceActiveFocus();
        else edit.forceActiveFocus();
    }
    function perform(action, reviewed) {
        const next = destination;
        destination = "";
        pending = "";
        if (action === "save" && workingFile) {
            readFile(reviewed ? "update" : "save");
        } else if (action === "save" || action === "delete" || action === "link") {
            studio.change(action, action === "link" && bound ? "" : selected, name.text.trim(), sourceText, reviewed);
        } else if (action === "pick") {
            draft(next, items.find(item => item.id === next).name, studio.source(next));
        } else if (action === "new" || action === "copy") {
            if (action === "copy") draft("", studio.copyName(name.text.trim() || current.name), sourceText, true);
            else draft("", "", example);
            name.forceActiveFocus();
            name.selectAll();
        } else if (action === "import") {
            draft("", "", next, true);
            name.forceActiveFocus();
            report("Imported as an unlinked draft. Give it a name to save it.");
        } else {
            leaving = true;
            close();
            leaving = false;
            if (action !== "cancel") Qt.callLater(() => finish(action));
        }
    }
    function editSource() {
        if (selected) {
            readFile("edit");
        } else if (savable) {
            afterSave = "edit";
            ask("save");
        } else {
            name.forceActiveFocus();
            report("Name the script to create its working copy.", true);
        }
    }
    function save(test) {
        afterSave = test ? "test" : "";
        if (savable) ask("save");
    }
    function readFile(action) {
        refresh.stop();
        checkAgain = false;
        readingFor = action;
        studio.workspace(selected, action === "edit" ? Math.max(1, errorLine) : 0);
    }
    function changed() {
        if (!workingFile) return;
        checkAgain = true;
        if (editing) refresh.restart();
    }
    onEditingChanged: if (editing && checkAgain) refresh.restart()
    onActiveChanged: if (active) changed()
    Timer {
        id: refresh
        interval: 150
        onTriggered: if (panel.editing && panel.workingFile) panel.readFile("watch")
    }
    function test() {
        if (workingFile) readFile("test");
        else simulate();
    }
    function simulate() {
        help = false;
        output = "";
        errorLine = -1;
        report("");
        studio.test(sourceText, eventType, number);
    }
    onClosing: event => {
        if (leaving || !dirty) return;
        event.accepted = false;
        ask("cancel");
    }
    onVisibleChanged: if (initialized && !visible) {
        workingFile = "";
        refresh.stop();
        studio.release();
        loaded = false;
        initialName = "";
        name.clear();
        selected = linked = "";
        sourceText = original = "";
        output = "";
        help = false;
        errorLine = -1;
        report("");
        items = [];
    }
    Connections {
        target: panel.studio
        function onReady(operation, id, link, issue) {
            if (!panel.visible) return;
            if (issue) {
                panel.report(issue, true);
                panel.afterSave = "";
                return;
            }
            panel.review = panel.studio.review();
            panel.items = panel.studio.catalog();
            panel.linked = link;
            panel.loaded = true;
            if (operation === "open" || operation === "delete") {
                const next = panel.items.find(item => item.id === link) ?? panel.items[0];
                if (next) panel.draft(next.id, next.name, panel.studio.source(next.id));
                else panel.draft("", "", panel.example);
            } else if (operation === "save") {
                panel.selected = id;
                panel.initialName = name.text = name.text.trim();
                panel.original = panel.sourceText;
                panel.report("Saved " + name.text + ".");
                if (panel.afterSave === "edit") panel.editSource();
                else if (panel.afterSave === "test") panel.simulate();
            } else if (operation === "allow" || operation === "forget") {
                panel.report(operation === "forget" ? "Access removed." : panel.host.demo ? "Preview updated." : "Access saved for this device.");
            } else {
                panel.report(link ? "Linked to " + panel.profile + "." : "Link removed. The script stays in the library.");
            }
            panel.afterSave = "";
            const index = panel.items.findIndex(item => item.id === panel.selected);
            if (index >= 0) list.positionViewAtIndex(index, ListView.Contain);
        }
        function onFileChanged() { panel.changed(); }
        function onWorkspaceReady(text, path, issue) {
            if (!panel.visible) return;
            const action = panel.readingFor;
            panel.readingFor = "";
            if (issue) {
                panel.afterSave = "";
                panel.report(issue, true);
                return;
            }
            const first = !panel.workingFile;
            panel.workingFile = path;
            if (first) panel.changed(); // Cover an edit between opening and attaching the watch.
            if (text !== panel.sourceText) {
                panel.afterSave = "";
                panel.sourceText = text;
                panel.output = "";
                panel.errorLine = -1;
                panel.report(action === "test" || action === "save" || action === "update"
                    ? "The file changed. Review this version and try again."
                    : "Reloaded script.lua. The saved library version is unchanged.");
            } else if (action === "test") {
                panel.simulate();
            } else if (action === "save" || action === "update") {
                panel.studio.change("save", panel.selected, name.text.trim(), text, action === "update");
            } else if (action !== "watch") {
                panel.report("Save updates the library. Test uses the preview.");
            }
        }
        function onFileReady(exporting, text, issue) {
            if (!panel.visible) return;
            if (issue) panel.report(issue, true);
            else if (exporting) panel.report("Exported the current draft.");
            else if (!text.length) panel.report("The file is empty. Your draft is unchanged.", true);
            else panel.ask("import", text);
        }
        function onResult(log, error) {
            panel.output = (log + (error ? "\n" + error : "")).replace(/\n$/, "");
            const match = error.match(/draft:(\d+):/);
            panel.errorLine = match ? Number(match[1]) : -1;
            panel.report(error ? error.split("\n")[0] : "Test complete. All actions were simulated.", !!error);
        }
    }
    Native.FileDialog {
        id: importer
        objectName: "scriptImportDialog"
        onRejected: panel.keepEditing()
        title: "Import script"
        nameFilters: ["Lua scripts (*.lua)", "Text files (*.txt)"]
        onAccepted: panel.studio.file(selectedFile, false, "")
    }
    Native.FileDialog {
        id: exporter
        objectName: "scriptExportDialog"
        onRejected: panel.keepEditing()
        title: "Export draft"
        nameFilters: ["Lua scripts (*.lua)"]
        defaultSuffix: "lua"
        fileMode: Native.FileDialog.SaveFile
        onAccepted: panel.studio.file(selectedFile, true, panel.sourceText)
    }
    Shortcut { sequence: "Ctrl+S"; enabled: panel.active && panel.editing; onActivated: {
        if (panel.savable) panel.save(false);
        else if (!name.text.trim()) {
            name.forceActiveFocus();
            panel.report(panel.saveBlock, true);
        }
    } }
    Shortcut { sequence: "F5"; enabled: panel.active && panel.editing; onActivated: panel.test() }
    Shortcut { sequence: "Escape"; enabled: panel.active && !panel.picking; onActivated: {
        if (panel.pending) panel.keepEditing();
        else if (panel.studio.running) panel.studio.stop();
        else if (panel.liveView) {
            if (permissions.confirming) permissions.confirming = false;
            else panel.liveView = false;
        }
        else if (panel.help) panel.help = false;
        else panel.close();
    } }
    component Field: C.TextField {
        height: 36
        font.pixelSize: 15
        font.family: "Lato"
        color: "#c3f8e9"
        placeholderTextColor: "#90bcb4"
        leftPadding: 10
        selectByMouse: true
        background: Well { radius: 5; base: "#112529" }
    }
    component Button: Cap { height: 36; size: 14; width: 90 }
    Item {
        parent: panel.workArea
        anchors.fill: parent
        Well {
            id: library
            width: Math.min(355, Math.max(232, parent.width * .24))
            height: parent.height - 55
            base: "#182228"
            Ink { x: 14; y: 13; stamp: true; text: "Linked to this profile" }
            Ink {
                x: 14; y: 35; width: parent.width - 28
                display: true
                text: panel.activeName
                objectName: "scriptLinked"
                Help { text: parent.truncated ? parent.text : "" }
            }
            Button {
                x: 11; y: 70; width: parent.width - 22
                text: panel.bound ? "Unlink" : "Link to profile"
                latched: panel.bound
                objectName: "scriptLink"
                enabled: panel.editing && !!panel.current && !panel.dirty
                hint: panel.editBlock || (panel.dirty || !panel.current ? "Save the draft first."
                    : panel.bound ? "Remove the link and keep this script in the library."
                    : "Link a saved script to this profile. Links never enable live input.")
                onClicked: panel.ask("link")
            }
            Button {
                id: accessButton
                objectName: "scriptAccess"
                x: 11; y: 112; width: parent.width - 22
                text: panel.liveView ? "‹  Script" : "Live access…"
                enabled: panel.loaded && !panel.pending && !panel.picking && !panel.studio.running && !panel.studio.busy
                    && (panel.originalDevice.page === 0 || panel.originalDevice.page === 1)
                hint: "Check this device’s mapped controls and review or revoke script outputs."
                latched: panel.liveView
                onClicked: { panel.liveView = !panel.liveView; panel.report(""); }
            }
            Trim { y: 158; x: 7; width: parent.width - 14 }
            Ink { x: 14; y: 173; text: "Scripts"; stamp: true }
            Button {
                objectName: "scriptNew"
                anchors.right: parent.right; anchors.rightMargin: 11
                y: 165; height: 31; width: 75
                enabled: panel.editing
                text: "New"
                hint: panel.editBlock || "Start an unlinked script with an example event handler."
                onClicked: panel.ask("new")
            }
            ListView {
                id: list
                objectName: "scriptLibrary"
                x: 10; y: 206; width: parent.width - 20; height: parent.height - y - 59
                clip: true; spacing: 4
                model: panel.items
                enabled: panel.editing
                boundsBehavior: Flickable.StopAtBounds
                delegate: Cap {
                    required property int index
                    required property var modelData
                    width: list.width - rail.gutter; height: 40
                    objectName: "scriptItem_" + index
                    latched: panel.selected === modelData.id
                    text: (modelData.id === panel.linked ? "◆  " : "") + modelData.name
                    hint: modelData.name + (modelData.uses.length ? "\nLinked to " + modelData.uses.join(", ") : "\nUnlinked")
                    onClicked: panel.choose(modelData.id)
                }
                Ink {
                    anchors.centerIn: parent
                    visible: !list.count && panel.loaded
                    stamp: true
                    text: "No saved scripts"
                }
            }
            ListScroll { id: rail; view: list }
            Row {
                x: 10; y: parent.height - 46; spacing: 6
                Button {
                    width: (library.width - 26) / 2
                    text: "Duplicate"
                    objectName: "scriptCopy"
                    enabled: panel.editing && !!panel.current
                    hint: panel.editBlock || (panel.current ? "Copy the draft. Existing links stay with the original."
                        : "Save the script before duplicating it.")
                    onClicked: panel.ask("copy")
                }
                Button {
                    width: (library.width - 26) / 2
                    text: "Delete"
                    objectName: "scriptDelete"
                    enabled: panel.editing && !!panel.current
                    hint: panel.editBlock || (panel.current ? "Review linked profiles before removing this script."
                        : "Select a saved script to delete.")
                    onClicked: panel.ask("delete")
                }
            }
        }
        Item {
            id: bench
            visible: !panel.liveView
            x: library.width + 14; width: parent.width - x; height: library.height
            Field {
                id: name
                objectName: "scriptName"
                width: parent.width - 386
                maximumLength: 80
                enabled: panel.editing
                placeholderText: "Script name"
                onTextEdited: panel.report("")
                Help { text: "Names are unique across profiles." }
            }
            Row {
                anchors.right: parent.right; spacing: 6
                Button {
                    objectName: "scriptImport"
                    width: 86; text: "Import…"; enabled: panel.editing
                    hint: panel.editBlock || "Open a local Lua file as an unlinked draft."
                    onClicked: importer.open()
                }
                Button {
                    objectName: "scriptExport"
                    width: 86; text: "Export…"; enabled: panel.editing
                    hint: panel.editBlock || "Save the draft to a local Lua file."
                    onClicked: {
                        exporter.selectedFile = panel.studio.exportTarget(exporter.currentFolder, name.text);
                        exporter.open();
                    }
                }
                Button {
                    width: 72; text: "Save"; enabled: panel.savable
                    objectName: "scriptSave"
                    hint: panel.saveBlock || "Save to the shared library · Ctrl+S"
                    onClicked: panel.save(false)
                }
                Button {
                    width: 115; text: "Save + test"; enabled: panel.savable
                    objectName: "scriptSaveTest"
                    hint: panel.editing && panel.selected && !panel.dirty ? "Already saved. Use Test or F5 to run it."
                         : panel.saveBlock || "Save first, then run a separate simulation."
                    onClicked: panel.save(true)
                }
            }
            Row {
                y: 46; spacing: 6
                Button {
                    id: edit
                    objectName: "scriptEdit"
                    width: 164
                    ivory: enabled
                    enabled: panel.editing
                    text: !panel.selected ? "Create and edit" : panel.errorLine > 0 ? "Edit line " + panel.errorLine : "Open in editor"
                    hint: panel.editBlock || (!panel.selected ? "Save this unlinked script and open its working copy."
                        : "Open script.lua in your editor. Saving there updates the preview.")
                    onClicked: panel.editSource()
                }
                Button {
                    objectName: "scriptReload"
                    width: 80; text: "Reload"
                    enabled: panel.editing && !!panel.workingFile
                    hint: panel.editBlock || (panel.workingFile ? "Read the working copy without updating the library."
                        : "Open the script in your editor to create a working copy.")
                    onClicked: panel.readFile("reload")
                }
                Ink {
                    width: bench.width - 256; height: 36
                    horizontalAlignment: Text.AlignRight
                    stamp: true
                    text: panel.workingFile ? (panel.edited ? "script.lua   /   Draft" : "script.lua   /   In library")
                        : panel.selected ? (panel.edited ? "Unsaved changes" : "Library copy") : "New script"
                    color: panel.edited ? "#ffb879" : "#c2c8ca"
                    Help { text: panel.workingFile || "Open the script in your editor to change the source." }
                }
            }
            Well {
                y: 92; width: bench.width; height: splitter.y - y
                base: "#101f24"
                Flickable {
                    id: sourceView
                    objectName: "scriptSourceView"
                    anchors.fill: parent; anchors.margins: 6
                    clip: true; boundsBehavior: Flickable.StopAtBounds
                    C.TextArea.flickable: C.TextArea {
                        id: preview
                        objectName: "scriptPreview"
                        Accessible.name: "Lua source preview"
                        readOnly: true
                        text: panel.sourceText
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        background: null
                        padding: 6; rightPadding: sourceRail.gutter + 6
                        color: "#c4eee6"; font.family: "Hack"; font.pixelSize: 14
                    }
                }
                ListScroll { id: sourceRail; view: sourceView }
            }
            Item {
                id: splitter
                width: parent.width; height: 18
                readonly property real resting: Math.round(bench.height * (1 - panel.consoleRatio))
                y: Math.max(210, Math.min(bench.height - 159, grip.previewY ?? resting))
                Trim { x: 4; y: 8; width: parent.width - 8 }
                MouseArea {
                    id: grip
                    objectName: "scriptDivider"
                    anchors.fill: parent
                    cursorShape: Qt.SplitVCursor
                    property real dy: 0
                    property real start: 0
                    property var previewY: null
                    Help { text: "Drag to resize the source preview and test console." }
                    onPressed: mouse => {
                        dy = mouse.y;
                        grip.start = splitter.y;
                    }
                    onPositionChanged: mouse => {
                        if (pressed) grip.previewY = Math.round(splitter.y + mouse.y - dy);
                    }
                    onCanceled: grip.previewY = null
                    onReleased: {
                        if (grip.previewY !== null && splitter.y !== start && bench.height > 0) {
                            const ratio = 1 - splitter.y / bench.height;
                            if (panel.savedLayout) panel.savedLayout.scriptConsole = ratio;
                            else panel.demoRatio = ratio;
                        }
                        grip.previewY = null;
                    }
                }
            }
            Row {
                id: tools
                y: splitter.y + splitter.height
                spacing: 6
                Choice {
                    objectName: "scriptEvent"
                    labels: ["Profile only", "G key", "M key", "Mouse button"]
                    current: panel.eventType
                    width: 145; height: 36
                    enabled: panel.editing
                    hint: panel.editBlock || "Add one press and release between profile activation and deactivation."
                    onChosen: i => { panel.eventType = i; panel.number = 1; }
                }
                Button {
                    objectName: "scriptLess"; text: "−"; width: 36
                    enabled: panel.editing && panel.eventType && panel.number > 1
                    hint: panel.editBlock || (!panel.eventType ? "Choose an input event first."
                        : enabled ? "Use the previous simulated control." : "This is the first control.")
                    onClicked: --panel.number
                }
                Ink {
                    width: 28; height: 36
                    display: true
                    horizontalAlignment: Text.AlignHCenter
                    text: panel.eventType ? panel.number : "—"
                }
                Button {
                    objectName: "scriptMore"; text: "+"; width: 36
                    enabled: panel.editing && panel.eventType && panel.number < [1,18,3,11][panel.eventType]
                    hint: panel.editBlock || (!panel.eventType ? "Choose an input event first."
                        : enabled ? "Use the next simulated control." : "This is the last control.")
                    onClicked: ++panel.number
                }
                Button {
                    objectName: "scriptTest"
                    text: panel.studio.running ? "Stop" : "Test"
                    orange: true; width: 74
                    enabled: panel.editing || panel.studio.running
                    hint: panel.studio.running ? "Stop this test." : panel.editBlock || "Run the draft with simulated input only · F5"
                    onClicked: panel.studio.running ? panel.studio.stop() : panel.test()
                }
                Button {
                    objectName: "scriptClearConsole"
                    text: "Clear"; width: 68
                    enabled: panel.editing && !panel.help
                    hint: panel.editBlock || (panel.help ? "Close the API reference to clear the console." : "Clear the test console.")
                    onClicked: { panel.output = ""; panel.errorLine = -1; panel.report(""); }
                }
                Button {
                    objectName: "scriptReference"
                    text: "API"; width: 55
                    enabled: panel.editing
                    latched: panel.help
                    hint: panel.editBlock || (panel.help ? "Return to the test console."
                        : "Show the events and functions available to the simulation.")
                    onClicked: panel.help = !panel.help
                }
            }
            Well {
                y: tools.y + 43
                width: parent.width; height: parent.height - y
                base: "#101b20"
                Flickable {
                    id: outputView
                    objectName: "scriptOutput"
                    anchors.fill: parent; anchors.margins: 6
                    clip: true; boundsBehavior: Flickable.StopAtBounds
                    C.TextArea.flickable: C.TextArea {
                        id: consoleText
                        objectName: "scriptConsole"
                        Accessible.name: "Script output"
                        readOnly: true
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        background: null
                        padding: 4; rightPadding: logRail.gutter + 6
                        color: "#bcdcd6"; font.family: "Hack"; font.pixelSize: 13
                        selectByMouse: true
                        readonly property bool showingLinks: ["save","delete","link"].includes(panel.pending)
                        text: showingLinks
                              ? "Linked profiles\n" + (panel.uses.join("\n") || "None") : panel.help ? panel.reference : panel.output
                        placeholderText: "Test output"
                        placeholderTextColor: "#93a8a9"
                        // Resolve the current page after wrapping. A pending result
                        // must never move a reference page opened in the meantime.
                        function revealPage() {
                            const tail = !showingLinks && !panel.help && length > 0;
                            cursorPosition = tail ? length : 0;
                            logRail.seek(tail ? logRail.travel : 0);
                        }
                        onTextChanged: {
                            logRail.interrupt();
                            Qt.callLater(revealPage);
                        }
                    }
                }
                ListScroll { id: logRail; view: outputView }
            }
        }
        ScriptAccess {
            id: permissions
            visible: panel.liveView
            x: bench.x; width: bench.width; height: bench.height
            host: panel.host
            review: panel.review
            profile: panel.profile
            unit: panel.originalDevice.uid
            page: panel.originalDevice.page
            deviceName: panel.originalDevice.name
            title: panel.activeName
            linked: !!panel.linked
            bound: panel.bound
            saved: panel.bound && !panel.edited
            busy: panel.studio.busy || !!panel.pending
            onPermit: (outputs, selection) => panel.studio.permit(outputs, selection)
        }
        Ink {
            x: 20; y: parent.height - 40; height: 36
            width: parent.width - 40 - (panel.pending ? 265 : !panel.loaded ? 100 : 0)
            objectName: "scriptStatus"
            color: panel.pending || panel.failed ? "#ffb879" : "#c5dcda"
            text: panel.pending === "save" ? "Update all linked profiles and clear this script’s live access?"
                : panel.pending === "delete" ? "Delete the script and its links? External files will stay on disk."
                : panel.pending === "link" ? panel.bound ? "Remove this profile’s link?" : "Replace “" + panel.activeName + "” for this profile?"
                : panel.pending === "close" && panel.host.serviceStopped ? "Tray stopped. Discard this draft and close?"
                : panel.pending === "import" ? "Discard your changes and open the imported draft?"
                : panel.pending ? (panel.workingFile ? "Discard this preview? The external file will stay on disk." : "Discard changes to this draft?")
                : panel.studio.busy ? "Working…"
                : panel.studio.running ? "Testing simulated events…"
                : panel.host.serviceStopped && !panel.failed ? "Tray stopped. Save your work and reopen Crosspoint."
                : panel.message || (panel.liveView ? "Live access applies only to the saved link." :
                    panel.workingFile ? "Save updates the library. Test uses the preview." : "Test simulates events. Live access is separate.")
            Help { text: parent.truncated ? parent.text : "" }
        }
        Button {
            objectName: "retryScripts"
            anchors.right: parent.right; anchors.rightMargin: 20; y: parent.height - 40
            visible: !panel.loaded && !panel.studio.busy
            text: "Retry"
            hint: "Read the script library again for " + panel.profile + "."
            onClicked: panel.studio.open(panel.profile)
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 20; y: parent.height - 40; spacing: 6
            visible: !!panel.pending
            Button {
                text: "Keep editing"; width: 125
                objectName: "scriptStay"
                onClicked: panel.keepEditing()
            }
            Button {
                objectName: "scriptConfirm"
                text: panel.pending === "save" ? "Update" : panel.pending === "delete" ? "Delete" :
                      panel.pending === "link" ? panel.bound ? "Unlink" : "Replace" : "Discard"
                width: 124; orange: true
                onClicked: panel.perform(panel.pending, true)
            }
        }
    }
}

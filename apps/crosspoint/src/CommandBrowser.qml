pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Dialogs as Native

ToolWindow {
    id: tool
    objectName: "commandWindow"
    required property Session session
    readonly property var browser: session.host.commandBrowser
    readonly property var chosen: browser.choice >= 0 ? browser.titles[browser.choice] : null
    readonly property string query: search.text.trim().toLowerCase()
    readonly property var results: !query ? browser.titles : browser.titles.filter(t =>
        t.name.toLowerCase().includes(query) || t.steam.includes(query))
    readonly property bool linked: session.profile.commandLinked
    property bool removing: false
    signal returnToCommands(bool applied)
    caption: "Game command catalog"
    role: session.host.demo ? "" : "commands"
    minimumWidth: 904
    minimumHeight: 560
    opening: Qt.size(1080, 680)
    function openCatalog() {
        if (!visible) {
            removing = false;
            search.clear();
            browser.start(session.current);
        }
        present(false);
    }
    function done(applied = false) {
        close();
        returnToCommands(applied);
    }
    onClosing: {
        chooser.close();
        browser.cancel();
    }
    Shortcut { sequence: "Escape"; onActivated: { if (tool.removing) tool.removing = false; else tool.close(); } }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: search.enabled
        onActivated: {
            search.forceActiveFocus(Qt.ShortcutFocusReason);
            search.selectAll();
        }
    }
    Connections {
        target: tool.session
        function onCurrentChanged() { if (tool.visible) tool.close(); }
        function onSelectedUidChanged() { if (tool.visible) tool.close(); }
    }
    Connections {
        target: tool.browser
        function onApplied() {
            tool.session.refreshFields();
            tool.done(true);
        }
        function onSelectionChanged() { previewScroll.resetPosition(); }
        function onResultsChanged() { search.clear(); }
    }
    Native.FileDialog {
        id: chooser
        objectName: "commandFileDialog"
        title: "Open a G HUB applications.json catalog"
        nameFilters: ["JSON files (*.json)"]
        onAccepted: tool.browser.openFile(selectedFile)
    }
    Item {
        parent: tool.workArea
        anchors.fill: parent
        Ink {
            width: parent.width - 402
            height: 43
            display: true
            font.pixelSize: 18
            text: tool.session.profile.title + "   /   " + tool.browser.application
            Help { text: parent.text }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            enabled: !tool.browser.busy && !tool.removing
            Cap {
                width: 173
                objectName: "catalogFile"
                text: "Open JSON…"
                hint: "Review game commands from a local G HUB applications.json file."
                onClicked: chooser.open()
            }
            Cap {
                width: 210
                objectName: "catalogDownload"
                text: "Load from Logitech"
                hint: "Get the public command catalog over HTTPS. No account or installed game list is sent."
                onClicked: tool.browser.download()
            }
        }
        Item {
            id: list
            y: 56
            height: parent.height - 148
            width: Math.round(parent.width * 0.38)
            enabled: !tool.removing && !tool.browser.busy
            MatchField {
                id: search
                objectName: "catalogSearch"
                width: parent.width
                height: 42
                rightPadding: 60
                placeholderText: "Find title or Steam ID"
                color: "#f5f6ef"
                placeholderTextColor: "#acc4c3"
                font.pixelSize: 16
                background: Well { base: "#14252b" }
                scroll: titlesScroll
                onPicked: entry => tool.browser.select(entry.row)
                Ink {
                    x: parent.width - 55
                    width: 44
                    height: parent.height
                    horizontalAlignment: Text.AlignRight
                    display: true
                    text: tool.results.length
                }
            }
            Well {
                y: 50
                width: parent.width
                height: parent.height - y
                base: "#131e25"
                Ink {
                    anchors.centerIn: parent
                    width: parent.width - 28
                    height: 100
                    horizontalAlignment: Text.AlignHCenter
                    visible: !games.count
                    wrapMode: Text.WordWrap
                    text: tool.browser.busy ? "Loading…" : tool.browser.titles.length ? "No matching titles"
                          : "Load the public catalog or open a local copy."
                    color: "#b6ccce"
                }
                ListView {
                    id: games
                    objectName: "catalogTitles"
                    anchors.fill: parent
                    anchors.margins: 7
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    spacing: 4
                    cacheBuffer: 0
                    model: tool.results
                    delegate: Cap {
                        id: titleKey
                        required property int index
                        required property var modelData
                        width: games.width - 17
                        height: 43
                        objectName: "chooseCatalog_" + modelData.row
                        text: (modelData.match ? "Match   ·   " : "") + modelData.name
                        latched: tool.browser.choice === modelData.row
                        MatchCursor { visible: titleKey.index === search.cursorRow }
                        hint: modelData.name + (modelData.steam ? "   /   Steam " + modelData.steam : "") +
                              "\n" + modelData.source
                        onClicked: tool.browser.select(modelData.row)
                    }
                }
                ListScroll { id: titlesScroll; view: games }
            }
        }
        Well {
            x: list.width + 14
            y: list.y
            width: parent.width - x
            height: list.height
            base: "#121f25"
            Ink {
                x: 16
                y: 8
                width: parent.width - 32
                height: 30
                display: true
                font.pixelSize: 17
                text: tool.chosen?.name ?? "Review shortcuts"
                Help { text: parent.text }
            }
            Ink {
                x: 16
                y: 38
                width: parent.width - 32
                height: 24
                color: tool.chosen && !tool.chosen.match ? "#ffc28f" : "#cbdbdd"
                text: tool.chosen ? (tool.chosen.match ? "Steam match" : "Manual choice") +
                      "   /   " + preview.count + " commands   /   " + tool.browser.unbound + " unbound"
                    : "Choose a game on the left."
            }
            ListView {
                id: preview
                objectName: "catalogCommands"
                x: 12
                y: 73
                width: parent.width - 25
                height: parent.height - y - 64
                model: tool.browser.rows
                cacheBuffer: 0
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 2
                delegate: Rectangle {
                    required property var modelData
                    id: item
                    width: preview.width - 17
                    height: 44
                    color: "#202e35"
                    radius: 4
                    Rectangle {
                        x: 9
                        y: 12
                        width: 19
                        height: 19
                        radius: 3
                        color: item.modelData.color
                        border.color: "#0c1214"
                    }
                    Ink {
                        x: 38
                        y: 2
                        width: parent.width - 198
                        height: 23
                        text: item.modelData.name
                    }
                    Ink {
                        x: 38
                        y: 23
                        width: parent.width - 198
                        height: 18
                        text: item.modelData.category
                        color: "#aec6cb"
                        font.pixelSize: 13
                    }
                    Ink {
                        x: parent.width - 160
                        width: 149
                        height: parent.height
                        horizontalAlignment: Text.AlignRight
                        font.pixelSize: 14
                        color: item.modelData.unbound ? "#ffc28f" : "#afe2db"
                        text: item.modelData.unbound ? "Unbound" : item.modelData.keys
                    }
                    Help {
                        text: item.modelData.name + "   /   " + item.modelData.category +
                              "\n" + (item.modelData.keys || "No shortcut") +
                              (item.modelData.unbound ? "   ·   Choose supported keys in Commands." : "")
                    }
                }
            }
            ListScroll { id: previewScroll; view: preview }
            Ink {
                x: 16
                y: parent.height - 58
                height: 52
                width: parent.width - 32
                wrapMode: Text.WordWrap
                color: "#c8d8d9"
                text: "All variants of this game share these defaults. Your edits and assignments stay separate."
            }
        }
        Ink {
            objectName: "catalogStatus"
            y: parent.height - 90
            height: 37
            width: parent.width
            text: tool.removing ? "Detach commands for all variants? Overrides return if you reattach the same commands." :
                  tool.chosen && !tool.results.some(t => t.row === tool.browser.choice) ? "Selection hidden. Clear the search or select a visible title." :
                  tool.browser.message || (tool.linked ? "Attached   /   " + (tool.session.profile.commandSource || "File unavailable") :
                  "Choose a source to see the available commands.")
            color: "#f4d3af"
            Help { text: parent.text }
        }
        Cap {
            y: parent.height - 44
            x: 18
            objectName: "detachCatalog"
            visible: tool.linked && !tool.removing
            enabled: !tool.browser.busy
            text: "Detach…"
            hint: "Review removal of the current command defaults."
            onClicked: tool.removing = true
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 18
            y: parent.height - 44
            spacing: 10
            Cap {
                objectName: "cancelCatalog"
                text: tool.removing || tool.browser.busy ? "Cancel" : "Back"
                hint: tool.removing ? "Keep the attached commands and continue browsing."
                    : tool.browser.busy ? "Stop this operation and return to Commands."
                    : "Return without changing the selected commands."
                onClicked: { if (tool.removing) tool.removing = false; else tool.done(); }
            }
            Cap {
                width: 212
                objectName: "confirmCatalog"
                text: tool.removing ? "Detach commands" : "Use these commands"
                enabled: !tool.browser.busy && (tool.removing || (tool.chosen !== null &&
                         tool.results.some(t => t.row === tool.browser.choice)))
                ivory: enabled
                hint: tool.removing ? "Return to custom commands for this game." :
                      "Save this command set locally. Lighting and assignments remain under your control."
                onClicked: tool.browser.apply(tool.session.current, tool.removing)
            }
        }
    }
}

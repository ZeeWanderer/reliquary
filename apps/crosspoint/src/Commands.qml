pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

Item {
    id: panel
    required property Session session
    signal mix(string field, string color)
    signal browse()
    readonly property string gameId: session.host.match(session.current)
    readonly property bool builtIn: session.builtInGame(gameId)
    property bool colors: false
    // Each side of the switch leads to a different set of saved edits.
    readonly property int paletteMarks: (session.marks("groups/commands") & 1) |
        (session.settingMarks("commandLighting") & 2) |
        (session.commandColors.some(field => session.settingMarks(field) & 2) ? 2 : 0)
    readonly property int bindingMarks: session.gameCommands.some(field => session.settingMarks(field) & 2) ? 2 : 0
    required property int boardWidth
    signal done()
    readonly property bool lightsOnly: session.selection.some(code => !session.layout.some(k => k.code === code))
    readonly property string selection: lightsOnly ? "" : session.selection.join("+")
    readonly property string name: query.text.trim()
    readonly property string needle: name.toLowerCase()
    property string category: ""
    readonly property var entries: session.gameCommands.filter(field =>
        (!category || session.commandColorField(field) === category) &&
        (!needle || session.commandName(field).toLowerCase().includes(needle) ||
         (!category && session.commandCategory(field).toLowerCase().includes(needle)) ||
         String(session.edits[field]).toLowerCase().includes(needle)))
    readonly property bool canAdd: !category && !!selection && !!name && name.length <= 44 && !name.includes("/") &&
        !session.gameCommands.some(field => session.commandName(field).toLowerCase() === needle)
    function showCategory(field) {
        category = field;
        colors = false;
        query.clear();
        query.forceActiveFocus();
    }
    function presentKeys(field) {
        return String(session.edits[field] || "").split("+").filter(key => session.layout.some(item => item.code === key));
    }
    function selectCommand(field) {
        const keys = presentKeys(field);
        if (!keys.length) return;
        session.selectKeys(keys);
        done();
    }
    function search() {
        colors = false;
        query.forceActiveFocus(Qt.ShortcutFocusReason);
        query.selectAll();
    }
    Component.onCompleted: search()
    Ink {
        width: panel.boardWidth - (catalogButton.visible ? 132 : 0)
        height: 36
        text: "COMMAND KEYS    /    " + panel.session.profile.title
        Help { text: parent.truncated ? parent.text : "" }
        display: true
        font.pixelSize: 16
    }
    Cap {
        id: catalogButton
        objectName: "commandCatalog"
        visible: !panel.builtIn
        enabled: !!panel.gameId
        x: panel.boardWidth - width
        width: 122
        height: 36
        text: "Catalog…"
        latched: panel.session.profile.commandLinked
        hint: !panel.gameId ? "Set a profile application ID first." :
              panel.session.profile.commandSource ? "Using " + panel.session.profile.commandSource + ". Change or detach this game's commands." :
              panel.session.profile.commandLinked ? "Catalog unavailable. Reattach or disconnect it." :
              "Review default shortcuts and colors for this game."
        onClicked: panel.browse()
    }
    Ink {
        objectName: "commandSelection"
        y: parent.height - 68
        width: panel.boardWidth - 108
        height: 32
        display: true
        text: panel.lightsOnly ? "Select keys below the round controls"
            : panel.selection ? panel.session.selection.join(" + ") : "Select keys for a shortcut"
        color: panel.selection ? "#ffbc85" : "#c4cdd3"
        font.pixelSize: 15
        Help { text: parent.truncated ? parent.text : "" }
    }
    Ink {
        y: parent.height - 36
        width: panel.boardWidth - 108
        height: 31
        text: "Ctrl+click to toggle a key. Shift adds keys."
        font.pixelSize: 14
        color: "#c4cdd3"
    }
    Cap {
        x: panel.boardWidth - width
        y: parent.height - 57
        width: 96
        height: 41
        enabled: panel.session.selection.length > 0
        text: "Clear"
        objectName: "clearCommandSelection"
        hint: "Clear the selection. Keep saved shortcuts and colors."
        onClicked: panel.session.selectKeys([])
    }
    Item {
        id: rail
        x: panel.boardWidth + 18
        width: parent.width - x
        height: parent.height
        readonly property int filterWidth: Math.min(176, Math.floor(width * .32))
        NavigationKey {
            id: bindings
            width: Math.floor((parent.width - 114) / 2)
            height: 36
            objectName: "commandBindings"
            marks: panel.bindingMarks
            text: "Key bindings"
            latched: !panel.colors
            hint: "Find or change the keys for a command."
            onClicked: panel.search()
        }
        NavigationKey {
            x: bindings.width + 7
            width: bindings.width
            height: 36
            objectName: "commandColors"
            marks: panel.paletteMarks
            text: "Colors"
            latched: panel.colors
            hint: "Light command keys by category in this game."
            onClicked: panel.colors = true
        }
        Cap {
            anchors.right: parent.right
            width: 100
            height: 36
            text: "Done"
            objectName: "commandsDone"
            onClicked: panel.done()
        }
        Loader {
            y: 46
            width: parent.width
            height: parent.height - y
            active: panel.colors
            sourceComponent: CommandColors {
                session: panel.session
                onMix: (field, color) => panel.mix(field, color)
                onFilter: field => panel.showCategory(field)
            }
        }
        Item {
            anchors.fill: parent
            visible: !panel.colors
            MatchField {
                id: query
                objectName: "commandFilter"
                x: 0
                y: 46
                width: parent.width - rail.filterWidth - 8
                height: 41
                color: "#b9f5ea"
                maximumLength: 256
                placeholderText: panel.category ? "Search in category"
                    : "Search or name a command"
                scroll: scrollBar
                eligible: field => panel.presentKeys(field).length > 0
                onPicked: field => panel.selectCommand(field)
            }
            Cap {
                objectName: "addCommand"
                visible: !panel.category
                anchors.right: parent.right
                y: 46
                width: rail.filterWidth
                height: 41
                enabled: panel.canAdd
                text: "Add command"
                hint: panel.canAdd ? "Use the selected keys for this command."
                    : "Select keys, then enter a unique name of up to 44 characters without a slash."
                onClicked: panel.session.change("cmd:" + panel.name, panel.selection)
            }
            Cap {
                objectName: "clearCommandCategory"
                visible: !!panel.category
                anchors.right: parent.right
                y: 46
                width: rail.filterWidth
                height: 41
                latched: true
                text: "×   " + panel.session.categoryName(panel.category)
                hint: "Clear " + panel.session.categoryName(panel.category) + " and show all commands."
                onClicked: panel.showCategory("")
            }
            Well {
                y: 97
                width: parent.width
                height: parent.height - y - 56
                Ink {
                    anchors.centerIn: parent
                    visible: !rows.count
                    text: panel.name ? "No matching commands" : "No commands saved for this profile"
                    color: "#bac6cc"
                }
                ListView {
                    id: rows
                    objectName: "commandResults"
                    anchors.fill: parent
                    anchors.margins: 7
                    model: panel.entries
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    spacing: 4
                    delegate: Row {
                        id: row
                        required property int index
                        required property string modelData
                        readonly property string label: panel.session.commandName(modelData)
                        readonly property string chord: panel.session.format(modelData, panel.session.edits[modelData])
                        readonly property bool original: modelData in panel.session.profile.values
                        width: rows.width - 20
                        spacing: 6
                        height: 44
                        NavigationKey {
                            width: row.width - setKeys.width - restore.width - 2 * row.spacing
                            height: 44
                            marks: panel.session.settingMarks(row.modelData) & 2
                            text: row.label + "    ·    " + row.chord
                            enabled: panel.presentKeys(row.modelData).length > 0
                            MatchCursor { visible: row.index === query.cursorRow }
                            objectName: "command_" + row.label
                            hint: panel.session.commandCategory(row.modelData) + " · " + text +
                                  (enabled ? " · Return to lighting with these keys selected." :
                                   panel.session.edits[row.modelData] ? " · Available in Assignments. This keyboard has no matching keys." :
                                   " · Select keys and choose Use selected to bind this command.")
                            onClicked: panel.selectCommand(row.modelData)
                        }
                        Cap {
                            id: setKeys
                            width: rail.width < 520 ? 100 : 116
                            height: 44
                            size: 13
                            text: "Use selected"
                            objectName: "assign_" + row.label
                            enabled: !!panel.selection && panel.selection !== panel.session.edits[row.modelData]
                            hint: "Match " + row.label + " to the selected keys in Crosspoint."
                            onClicked: panel.session.change(row.modelData, panel.selection)
                        }
                        Cap {
                            id: restore
                            width: rail.width < 520 ? 74 : 85
                            height: 44
                            size: 13
                            objectName: "reset_" + row.label
                            enabled: row.modelData in panel.session.local
                            text: row.original ? "Reset" : "Remove"
                            hint: row.original ? panel.session.sourceHint(row.modelData) : "Remove this command. Undo with Ctrl+Z after closing."
                            onClicked: panel.session.change(row.modelData, undefined)
                        }
                    }
                }
                ListScroll { id: scrollBar; view: rows }
            }
            Ink {
                anchors.bottom: parent.bottom
                height: 47
                width: parent.width
                font.pixelSize: 14
                wrapMode: Text.WordWrap
                color: "#d0d7dc"
                text: "Choose a command to highlight its keys. These shortcuts leave in-game controls unchanged."
            }
        }
    }
}

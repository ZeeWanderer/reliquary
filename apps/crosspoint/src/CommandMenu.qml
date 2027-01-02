pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

C.Popup {
    id: menu
    required property string prefix
    required property var entries
    required property var blockedReason
    readonly property bool hasActions: entries.some(row => !menu.blockedReason(row[0]))
    property var nameFor: command => command
    property var labelFor: entry => entry[1]
    signal chosen(string command)

    width: 220
    height: entries.length * 36 - 2 + 2 * padding
    padding: 6
    modal: true
    dim: false
    focus: true
    function focusNext(index, step) {
        for (let j = 1; j <= options.count; ++j) {
            const next = options.itemAt((index + options.count + j * step) % options.count);
            if (next?.enabled) {
                next.forceActiveFocus(Qt.TabFocusReason);
                return;
            }
        }
    }
    onOpened: focusNext(-1, 1)
    background: Rectangle {
        color: "#232b32"
        border.color: "#717e87"
        radius: 7
    }
    contentItem: Item {
        id: commands
        Repeater {
            id: options
            model: menu.entries
            Cap {
                id: item
                required property var modelData
                required property int index
                y: index * 36
                width: commands.width
                height: 34
                objectName: menu.prefix + menu.nameFor(modelData[0])
                text: menu.labelFor(modelData)
                readonly property string reason: menu.blockedReason(modelData[0])
                enabled: !reason
                hint: reason
                Accessible.description: reason
                showHint: !enabled && menu.visible
                hintCompanion: commands
                latched: activeFocus
                onClicked: {
                    const action = modelData[0];
                    menu.close();
                    menu.chosen(action);
                }
                Keys.onUpPressed: menu.focusNext(index, -1)
                Keys.onDownPressed: menu.focusNext(index, 1)
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                        const first = event.key === Qt.Key_Home;
                        menu.focusNext(first ? -1 : 0, first ? 1 : -1);
                        event.accepted = true;
                    }
                }
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                contentItem: Item {
                    Ink {
                        x: 8
                        width: parent.width - shortcut.width - 20
                        height: parent.height
                        color: item.ink
                        text: item.text
                        font.pixelSize: 14
                    }
                    Ink {
                        id: shortcut
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        height: parent.height
                        font.pixelSize: 13
                        color: item.ink
                        text: item.modelData[2] ?? ""
                    }
                }
            }
        }
    }
}

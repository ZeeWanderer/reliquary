pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

// A search cursor previews a list entry without selecting it. Resolve
// against the model so keyboard navigation also works before delegates exist.
C.TextField {
    id: field
    required property ListScroll scroll
    readonly property ListView list: scroll.view as ListView
    property var eligible: entry => true
    property int cursorRow: -1
    signal picked(var entry)

    color: "#bcf4e6"
    font.family: "Lato"
    font.pixelSize: 15
    leftPadding: 12
    selectByMouse: true
    placeholderTextColor: "#90bcb4"
    background: Well { radius: 5; base: "#112529" }

    function browse(step) {
        const rows = list.model;
        let i = cursorRow < 0 && step < 0 ? rows.length : cursorRow;
        for (let remaining = rows.length; remaining; --remaining) {
            i = (i + step + rows.length) % rows.length;
            if (eligible(rows[i])) {
                scroll.interrupt();
                list.positionViewAtIndex(i, ListView.Contain);
                cursorRow = i;
                return;
            }
        }
    }
    Connections {
        target: field.list
        function onModelChanged() {
            field.cursorRow = -1;
            field.scroll.resetPosition();
        }
        function onContentYChanged() { field.cursorRow = -1; }
    }
    onActiveFocusChanged: if (!activeFocus) cursorRow = -1
    Keys.onShortcutOverride: event => {
        if (event.key === Qt.Key_Escape && cursorRow >= 0)
            event.accepted = true;
    }
    Keys.onPressed: event => {
        if (inputMethodComposing)
            return;
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            event.accepted = event.isAutoRepeat;
            return;
        }
        if (event.key === Qt.Key_Escape && cursorRow >= 0)
            cursorRow = -1;
        else if ((event.key === Qt.Key_Up || event.key === Qt.Key_Down) && !event.modifiers)
            browse(event.key === Qt.Key_Up ? -1 : 1);
        else
            return;
        event.accepted = true;
    }
    onAccepted: {
        const rows = list.model;
        const index = cursorRow < 0 && rows.length === 1 ? 0 : cursorRow;
        cursorRow = -1;
        if (index >= 0 && index < rows.length && eligible(rows[index]))
            picked(rows[index]);
    }
}

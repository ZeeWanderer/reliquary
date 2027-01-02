pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

NavigationKey {
    id: choice
    property var branchMarks: null
    marks: branchMarks ? branchMarks.reduce((bits, row) => bits | row, 0) : -1
    required property var labels
    required property int current
    // Two profiles or controls can present identical labels and selections.
    property string destination: ""
    signal chosen(int index)
    text: (labels[current] ?? "Choose") + "  ▾"
    latched: menu.visible
    size: 13
    showHint: !menu.visible
    onClicked: menu.present()
    Keys.onDownPressed: menu.present()
    Keys.onUpPressed: menu.present()
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) menu.present(); }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) menu.present(); }

    C.Popup {
        id: menu
        objectName: choice.objectName + "Menu"
        property var options: []
        property int rowHeight: 34
        property string original
        parent: C.Overlay.overlay
        margins: 8
        padding: 6
        modal: true
        dim: false
        focus: true
        closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside

        function selection() {
            return JSON.stringify([choice.destination, choice.current, choice.labels]);
        }
        function present() {
            if (visible || !choice.enabled || !choice.visible || !choice.labels.length) return;
            const pos = choice.mapToItem(parent, 0, 0);
            const below = Math.floor(parent.height - pos.y - choice.height - 4 - margins);
            const above = Math.floor(pos.y - 4 - margins);
            options = Array.from(choice.labels);
            original = selection();
            const up = below < options.length * 34 + 2 * padding && above > below;
            const room = (up ? above : below) - 2 * padding;
            rowHeight = Math.max(29, Math.min(34, Math.floor(room / options.length)));
            const rows = Math.min(options.length, Math.max(1, Math.floor(room / rowHeight)));
            width = Math.min(parent.width - 2 * margins, Math.max(choice.width, rows < options.length ? 170 : 140));
            height = rows * rowHeight + 2 * padding;
            x = Math.round(Math.min(pos.x, parent.width - margins - width));
            y = Math.round(pos.y + (up ? -height - 4 : choice.height + 4));
            open();
        }
        function dismiss() {
            close();
            if (choice.visible && choice.enabled)
                choice.restoreFocus();
        }
        function accept(index, keyboard) {
            if (!visible || index < 0 || index >= options.length || selection() !== original) return;
            if (keyboard) dismiss();
            else close();
            choice.chosen(index);
        }
        function highlight(index) {
            bar.interrupt();
            stack.currentIndex = (index + options.length) % options.length;
            stack.positionViewAtIndex(stack.currentIndex, ListView.Contain);
            (stack.currentItem as NavigationKey)?.restoreFocus();
        }
        onOpened: {
            stack.forceLayout();
            highlight(Math.max(0, choice.current));
        }
        onClosed: options = []
        Connections {
            target: choice
            enabled: menu.visible
            function onDestinationChanged() { menu.close(); }
            function onCurrentChanged() { menu.close(); }
            function onLabelsChanged() { if (menu.selection() !== menu.original) menu.close(); }
            function onVisibleChanged() { if (!choice.visible) menu.close(); }
            function onEnabledChanged() { if (!choice.enabled) menu.close(); }
        }
        Connections {
            target: menu.parent
            enabled: menu.visible
            function onWidthChanged() { menu.close(); }
            function onHeightChanged() { menu.close(); }
        }
        background: Rectangle {
            color: "#232b32"
            border.color: "#717e87"
            radius: 7
        }
        contentItem: Item {
            ListScroll { id: bar; view: stack }
            ListView {
                id: stack
                objectName: choice.objectName + "Options"
                anchors.fill: parent
                clip: true
                interactive: false
                keyNavigationEnabled: false
                boundsBehavior: Flickable.StopAtBounds
                model: menu.options
                Keys.onPressed: event => {
                    const page = Math.max(1, Math.floor(height / menu.rowHeight) - 1);
                    switch (event.key) {
                    case Qt.Key_Up: menu.highlight(currentIndex - 1); break;
                    case Qt.Key_Down: menu.highlight(currentIndex + 1); break;
                    case Qt.Key_Home: menu.highlight(0); break;
                    case Qt.Key_End: menu.highlight(count - 1); break;
                    case Qt.Key_PageUp: menu.highlight(Math.max(0, currentIndex - page)); break;
                    case Qt.Key_PageDown: menu.highlight(Math.min(count - 1, currentIndex + page)); break;
                    case Qt.Key_Enter:
                    case Qt.Key_Return: if (!event.isAutoRepeat) menu.accept(currentIndex, true); break;
                    case Qt.Key_Escape:
                    case Qt.Key_Tab:
                    case Qt.Key_Backtab: menu.dismiss(); break;
                    default: return;
                    }
                    event.accepted = true;
                }
                delegate: NavigationKey {
                    required property int index
                    required property string modelData
                    width: stack.width - bar.gutter
                    height: menu.rowHeight
                    text: modelData
                    size: height < 32 ? 13 : 14
                    marks: choice.branchMarks?.[index] ?? -1
                    showHint: marks >= 0 || (contentItem as Text).truncated
                    latched: index === choice.current
                    objectName: choice.objectName + "_" + index
                    // The focused key handles Tab before the list sees it.
                    Keys.onTabPressed: menu.dismiss()
                    Keys.onBacktabPressed: menu.dismiss()
                    onClicked: menu.accept(index, visualFocus)
                }
            }
        }
    }
}

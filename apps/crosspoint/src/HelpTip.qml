pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

C.ToolTip {
    id: tip
    required property Window frame
    property Item owner
    property Item scope
    property bool preferBelow: false
    function accepts(item) {
        if (!scope)
            return true;
        for (let it = item; it; it = it.parent)
            if (it === scope)
                return true;
        return false;
    }
    function offer(item) {
        delayShow.restart();
        owner = item;
    }
    Timer { id: delayShow; interval: 480 }
    parent: frame.contentItem
    objectName: "controlHint"
    visible: !!owner && !delayShow.running && frame.active && owner.visible
    text: owner?.text ?? ""
    margins: 8
    padding: 10
    horizontalPadding: 14
    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside
    readonly property point origin: owner ? owner.mapToItem(parent, 0, 0) : Qt.point(0, 0)
    width: Math.min(350, Math.ceil(caption.implicitWidth) + 2 * horizontalPadding + 2)
    x: Math.round(Math.max(8, Math.min(frame.width - width - 8, origin.x + ((owner?.width ?? 0) - width) / 2)))
    y: {
        let above = origin.y - height - 7;
        let below = origin.y + (owner?.height ?? 0) + 7;
        // A slider can have a separate value or lamps on the line above.
        // Keep the pair readable if either side has enough room.
        const other = owner?.companion;
        if (other?.visible) {
            const box = other.mapToItem(parent, 0, 0, other.width, other.height);
            const top = Math.min(above, box.y - height - 7);
            const bottom = Math.max(below, box.y + box.height + 7);
            if (top >= 8 || bottom + height + 8 <= frame.height) {
                above = top;
                below = bottom;
            }
        }
        if (above < 8) return Math.round(below);
        if (below + height + 8 <= frame.height) {
            if (preferBelow) return Math.round(below);
            // Filtering can put a new result beneath a stationary pointer.
            // Keep the field that still owns the keyboard readable.
            const field = frame.activeFocusItem;
            if (field instanceof TextInput || field instanceof TextEdit) {
                const box = field.mapToItem(parent, 0, 0, field.width, field.height);
                const bottom = box.y + box.height;
                if (box.x < x + width && box.x + box.width > x && box.y < above + height
                        && bottom > above && bottom <= below)
                    return Math.round(below);
            }
        }
        return Math.round(above);
    }
    background: Rectangle {
        color: "#10171b"
        border.color: "#65747c"
        radius: 6
        Rectangle { x: 5; y: 7; height: parent.height - 14; width: 2; color: "#ffa568" }
    }
    contentItem: Ink {
        id: caption
        text: tip.text
        wrapMode: Text.Wrap
        font.pixelSize: 14
    }
}

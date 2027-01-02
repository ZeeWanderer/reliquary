pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: area
    required property var regions
    required property int selected
    required property string picture
    required property int linked
    readonly property int hoveredId: pointer.containsMouse && !drag
        ? pointer.regionAt(pointer.mouseX + pointer.x, pointer.mouseY + pointer.y)?.id ?? 0 : 0
    signal choose(int id)
    signal edited(var region)
    readonly property var current: regions.find(r => r.id === selected) ?? regions[0]
    property var drag: null
    readonly property var preview: drag ?? current
    readonly property var handles: ["nw", "n", "ne", "w", "e", "sw", "s", "se"]
    objectName: "sampleArea"
    activeFocusOnTab: true
    Accessible.name: "Monitor regions. Arrow keys move, Shift and arrows resize."
    function clamp(value, low, high) { return Math.min(high, Math.max(low, value)); }
    function moved(r, edge, dx, dy) {
        let x = r.x, y = r.y, right = x + r.w, bottom = y + r.h;
        if (!edge) {
            x = clamp(x + dx, 0, 100 - r.w);
            y = clamp(y + dy, 0, 100 - r.h);
            right = x + r.w;
            bottom = y + r.h;
        } else {
            if (edge.includes("w")) x = clamp(x + dx, 0, right - 2);
            if (edge.includes("e")) right = clamp(right + dx, x + 2, 100);
            if (edge.includes("n")) y = clamp(y + dy, 0, bottom - 2);
            if (edge.includes("s")) bottom = clamp(bottom + dy, y + 2, 100);
        }
        return Object.assign({}, r, {x, y, w: right - x, h: bottom - y});
    }
    Keys.onPressed: event => {
        if (!drag && [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].includes(event.key)) {
            const dx = event.key === Qt.Key_Left ? -1 : event.key === Qt.Key_Right ? 1 : 0;
            const dy = event.key === Qt.Key_Up ? -1 : event.key === Qt.Key_Down ? 1 : 0;
            edited(moved(current, (event.modifiers & Qt.ShiftModifier) ? "se" : "", dx, dy));
            event.accepted = true;
        }
    }
    Image {
        anchors.fill: parent
        source: area.picture
        cache: false
        asynchronous: true
    }
    Repeater {
        model: area.regions.length
        delegate: Rectangle {
            id: box
            required property int index
            readonly property bool chosen: area.regions[index]?.id === area.selected
            readonly property var region: (chosen ? area.preview : area.regions[index]) ?? area.current
            objectName: "sampleBox_" + region.id
            readonly property bool highlighted: !area.drag && area.linked === region.id
            z: highlighted ? 3 : chosen ? 2 : 1
            x: region.x * area.width / 100
            y: region.y * area.height / 100
            width: region.w * area.width / 100
            height: region.h * area.height / 100
            color: chosen ? "#10ffffff" : "#40000000"
            border.color: highlighted ? "#86f6da" : chosen ? "#fffbde" : "#b3ffffff"
            border.width: highlighted || chosen ? 2 : 1
            Rectangle {
                visible: parent.width >= 28 && parent.height >= 28
                anchors.centerIn: parent
                width: 23
                height: 20
                radius: 4
                color: parent.chosen ? "#fffbde" : "#bc101922"
                Ink {
                    anchors.centerIn: parent
                    text: box.index + 1
                    color: box.chosen ? "#212932" : "#ffffff"
                    font.pixelSize: 13
                }
            }
            Repeater {
                model: box.chosen ? area.handles : []
                Rectangle {
                    required property string modelData
                    width: 8
                    height: 8
                    x: (modelData.includes("w") ? 0 : modelData.includes("e") ? box.width : box.width / 2) - 4
                    y: (modelData.includes("n") ? 0 : modelData.includes("s") ? box.height : box.height / 2) - 4
                    radius: 2
                    border.color: "#0b141b"
                    color: "#fff9db"
                }
            }
        }
    }
    MouseArea {
        id: pointer
        anchors.fill: parent
        anchors.margins: -5
        z: 4
        hoverEnabled: true
        preventStealing: true
        property point start
        property string edge: ""
        function hit(x, y) {
            const r = area.current;
            const dx = x - r.x * area.width / 100, dy = y - r.y * area.height / 100;
            const w = r.w * area.width / 100, h = r.h * area.height / 100;
            if (dx < -6 || dy < -6 || dx > w + 6 || dy > h + 6)
                return "";
            const col = dx <= w / 2 ? "w" : "e", row = dy <= h / 2 ? "n" : "s";
            const side = Math.min(Math.abs(dx), Math.abs(w - dx)) <= 5;
            const end = Math.min(Math.abs(dy), Math.abs(h - dy)) <= 5;
            if (side && end) return row + col;
            if (side) return col;
            if (end) return row;
            return "";
        }
        function regionAt(localX, localY) {
            if (hit(localX, localY)) return area.current;
            const px = localX * 100 / area.width, py = localY * 100 / area.height;
            const inside = r => px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
            return inside(area.current) ? area.current : area.regions.slice().reverse().find(inside);
        }
        cursorShape: {
            const handle = pressed ? edge : hit(mouseX + x, mouseY + y);
            if (handle.length === 2)
                return handle === "ne" || handle === "sw" ? Qt.SizeBDiagCursor : Qt.SizeFDiagCursor;
            if (handle) return handle === "n" || handle === "s" ? Qt.SizeVerCursor : Qt.SizeHorCursor;
            return pressed && area.drag ? Qt.ClosedHandCursor : Qt.OpenHandCursor;
        }
        onPressed: event => {
            area.forceActiveFocus();
            start = Qt.point(event.x, event.y);
            edge = hit(event.x + x, event.y + y);
            if (!edge) {
                const target = regionAt(event.x + x, event.y + y);
                if (!target) return;
                area.choose(target.id);
            }
            area.drag = area.current;
        }
        onPositionChanged: event => {
            if (pressed && area.drag)
                area.drag = area.moved(area.current, edge, Math.round((event.x - start.x) * 100 / area.width),
                                       Math.round((event.y - start.y) * 100 / area.height));
        }
        onReleased: {
            if (area.drag) area.edited(area.drag);
            area.drag = null;
        }
        onCanceled: area.drag = null
    }
}

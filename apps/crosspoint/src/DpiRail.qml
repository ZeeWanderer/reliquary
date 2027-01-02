pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: rail
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: "DPI stage · " + target
    Accessible.description: instructions
    Accessible.onIncreaseAction: adjust(50)
    Accessible.onDecreaseAction: adjust(-50)
    Help {
        text: rail.tracking ? "" : rail.hovered.length > 1
            ? rail.hovered.join("  ·  ") + " DPI\nClick to make the next speed the default. Drag to move the selected speed."
            : "Click a stage to make it the default. Drag to change its speed. Pull down to remove."
              + (rail.levels.length < rail.limit ? "\nClick a gap to add a new default stage." : "")
    }
    required property var levels
    required property int active
    required property int shift
    required property string destination
    required property int limit
    signal choose(int level)
    signal add(int level)
    signal move(int oldLevel, int newLevel)
    signal remove(int level)
    // A gap press and a cancelled handle press both have no grabbed stage.
    property bool tracking: false
    property int grabbed: 0
    property int pending: 0
    property bool dragged: false
    property bool pulling: false
    readonly property bool removable: grabbed !== shift && levels.length > 1
    readonly property real span: width - 54
    readonly property real center: height / 2
    readonly property int preview: grabbed && dragged && !pulling ? pending : active
    // A trial can end as soon as its first edit is saved. Subsequent
    // keystrokes must still move that speed, even if the default lights up.
    property int edited: 0
    readonly property int target: edited && levels.includes(edited) ? edited : active
    readonly property string instructions: target + " DPI   ·   ← → to adjust   ·   " +
        (target === shift ? "Move Shift before deleting" : "Delete to remove")
    function nextFree(level, step) {
        do {
            level += step;
        } while (levels.includes(level));
        return level;
    }
    function adjust(step) {
        if (tracking || !enabled || !visible)
            return;
        const next = nextFree(target, step);
        if (next < 100 || next > 25600)
            return;
        move(target, next);
        if (levels.includes(next)) edited = next;
    }
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape && tracking) {
            cancel();
        } else if (tracking || (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            return;
        } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
            adjust(event.key === Qt.Key_Left ? -50 : 50);
        } else if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace) {
            if (!event.isAutoRepeat && target !== shift && levels.length > 1)
                remove(target);
        } else {
            return;
        }
        event.accepted = true;
    }
    // A save receipt can replace the table object and briefly interrupt
    // live trials. Only a different edit destination retires this cursor.
    onDestinationChanged: edited = 0
    onActiveFocusChanged: if (!activeFocus) {
        edited = 0;
        cancel();
    }

    // Leave most of the travel for the working range. The last three
    // octaves each occupy the same distance and have printed scale marks.
    function position(value) {
        return 27 + span * (value <= 3200 ? .61 * (value - 100) / 3100 : .61 + .13 * Math.log2(value / 3200));
    }
    function valueAt(x) {
        const t = Math.max(0, Math.min(1, (x - 27) / span));
        const raw = t <= .61 ? 100 + t * 3100 / .61 : 3200 * Math.pow(2, (t - .61) / .13);
        return 50 * Math.round(raw / 50);
    }
    // Neighboring speeds can project to the same pixel. Keep the printed
    // scale accurate and use one numbered handle for overlapping points.
    readonly property var handles: {
        const groups = [];
        for (const n of levels) {
            if (dragged && n === grabbed)
                continue;
            const previous = groups[groups.length - 1];
            if (!previous || position(n) - position(previous[previous.length - 1]) >= 25)
                groups.push([n]);
            else
                previous.push(n);
        }
        if (grabbed && dragged)
            groups.push([grabbed]);
        return groups;
    }
    function representative(group) {
        if (activeFocus && !tracking && group.includes(target))
            return target;
        return group.includes(active) ? active : group.includes(shift) ? shift : group[Math.floor(group.length / 2)];
    }
    function groupAt(x) {
        const value = nearest(x);
        return handles.find(group => group.includes(value)) ?? [];
    }
    readonly property var hovered: pointer.containsMouse ? groupAt(pointer.mouseX) : []
    function nearest(x) {
        let hit = 0, best = 14;
        for (const level of levels) {
            const distance = Math.abs(x - position(level));
            if (distance < best || (distance === best && level === active)) {
                hit = level;
                best = distance;
            }
        }
        return hit;
    }
    function cancel() {
        tracking = false;
        grabbed = 0;
        dragged = false;
        pulling = false;
    }
    onLevelsChanged: {
        if (edited && !levels.includes(edited)) edited = 0;
        cancel();
    }
    onActiveChanged: cancel()
    onWidthChanged: cancel()
    onHeightChanged: cancel()
    onVisibleChanged: if (!visible) cancel()
    Repeater {
        model: [100, 800, 1600, 2400, 3200, 6400, 12800, 25600]
        Ink {
            required property int modelData
            x: Math.round(rail.position(modelData) - width / 2)
            y: rail.center - 40
            font.pixelSize: 12
            color: "#bac6c8"
            text: modelData
        }
    }
    Repeater {
        model: 32
        Rectangle {
            required property int index
            width: 1
            height: (index <= 16 ? index % 4 : (index - 16) % 5) === 0 ? 12 : 6
            x: Math.round(rail.position(index === 0 ? 100 : index <= 16 ? index * 200 : Math.min(25600, 3200 * Math.pow(2, (index - 16) / 5))))
            y: rail.center - height - 5
            color: height === 12 ? "#a3afb4" : "#68727a"
        }
    }
    Rectangle {
        width: rail.span + 14
        height: 10
        radius: 4
        anchors.centerIn: parent
        color: "#060c0e"
        border.color: "#495051"
    }
    Repeater {
        model: rail.levels
        Rectangle {
            required property int modelData
            x: Math.round(rail.position(modelData)) - 1
            y: rail.center - 2
            width: 2
            height: 4
            color: modelData === rail.shift ? "#89e4cb" : "#eee5cf"
        }
    }
    Repeater {
        model: rail.handles
        Item {
            id: knob
            required property var modelData
            readonly property int level: rail.representative(modelData)
            readonly property bool selected: level === rail.active
            readonly property bool moving: level === rail.grabbed
            readonly property bool shift: level === rail.shift
            x: rail.position(moving && rail.dragged && !rail.pulling ? rail.pending : level)
            y: rail.center
            z: moving ? 3 : selected ? 2 : shift ? 1 : 0
            Ink {
                objectName: "dpiCluster_" + knob.level
                anchors.centerIn: parent
                visible: knob.modelData.length > 1
                text: knob.modelData.length
                font.pixelSize: 12
                font.weight: Font.Black
                color: "#121619"
                z: 1
            }
            Rectangle {
                anchors.centerIn: parent
                rotation: knob.shift ? 45 : 0
                width: knob.shift ? 19 : 22
                height: width
                radius: knob.shift ? 3 : 12
                antialiasing: true
                color: "#13181b"
                border.width: 2
                border.color: knob.shift ? "#89e4cb" : "#121619"
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: knob.shift ? 1 : 8
                    gradient: Gradient {
                        GradientStop {
                            position: 0
                            color: knob.selected ? "#ffcd74" : "#fcf8ed"
                        }
                        GradientStop {
                            position: 1
                            color: knob.selected ? "#eb6729" : "#ada698"
                        }
                    }
                }
            }
        }
    }
    Rectangle {
        visible: rail.activeFocus && !rail.tracking
        x: Math.round(rail.position(rail.target)) - width / 2
        y: rail.center - height / 2
        width: 34
        height: 34
        radius: 17
        color: "transparent"
        border.color: "#8dfce0"
    }
    Ink {
        anchors.horizontalCenter: parent.horizontalCenter
        y: rail.center + 19
        color: rail.pulling ? "#ffae78" : rail.activeFocus ? "#8dfce0" : "#aababe"
        font.pixelSize: 13
        text: rail.pulling ? (rail.removable ? "Release to remove " + rail.grabbed + " DPI" : "Move Shift to a different stage first")
            : rail.dragged && rail.levels.includes(rail.pending) && rail.pending !== rail.grabbed ? "Already a stage"
            : rail.activeFocus && !rail.tracking ? rail.instructions
            : rail.levels.length === rail.limit ? "Drag to adjust   ·   Pull down to remove"
            : "Click to add   ·   Drag to adjust   ·   Pull down to remove"
    }
    MouseArea {
        id: pointer
        objectName: "rail"
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: pressed && rail.grabbed ? Qt.ClosedHandCursor : rail.nearest(mouseX) ? Qt.OpenHandCursor : rail.levels.length < rail.limit ? Qt.CrossCursor : Qt.ArrowCursor
        property real startX
        property real startY
        onPressed: e => {
            rail.forceActiveFocus(Qt.MouseFocusReason);
            rail.edited = 0;
            rail.tracking = true;
            startX = e.x;
            startY = e.y;
            const group = rail.groupAt(startX);
            rail.grabbed = group.length ? rail.representative(group) : 0;
            rail.pending = rail.grabbed;
        }
        function updateDrag(x, y) {
            rail.dragged = rail.dragged || Math.hypot(x - startX, y - startY) >= Qt.styleHints.startDragDistance;
            if (rail.grabbed) {
                rail.pulling = rail.dragged && y - startY > 28;
                rail.pending = rail.valueAt(rail.position(rail.grabbed) + x - startX);
            }
        }
        onPositionChanged: e => { if (pressed && rail.tracking) updateDrag(e.x, e.y); }
        onReleased: e => {
            if (!rail.tracking)
                return;
            updateDrag(e.x, e.y);
            if (!rail.grabbed) {
                if (!rail.dragged)
                    rail.add(rail.valueAt(e.x));
            } else if (rail.pulling) {
                if (rail.removable)
                    rail.remove(rail.grabbed);
            } else if (rail.dragged)
                rail.move(rail.grabbed, rail.pending);
            else {
                const group = rail.groupAt(startX);
                const next = group.length > 1 && group.includes(rail.active)
                    ? group[(group.indexOf(rail.active) + 1) % group.length] : rail.grabbed;
                rail.choose(next);
            }
            rail.cancel();
        }
        onCanceled: rail.cancel()
    }
}

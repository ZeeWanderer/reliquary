pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import Reliquary.Desktop

Item {
    id: strip
    required property var editor
    property real zoom: 1
    property int target: -1
    property bool dragging: false
    property point pointer
    function aim() {
        if (pointer.y < -4 || pointer.y > film.height + 4 || !blocks.count) {
            target = -1;
            return;
        }
        // Include the narrow gaps between caps and the two ends.
        const x = pointer.x + film.contentX;
        let lo = 0, hi = blocks.count - 1;
        while (lo < hi) {
            const mid = (lo + hi) >> 1;
            const item = blocks.itemAt(mid);
            if (x < item.x + item.width + track.spacing / 2) hi = mid;
            else lo = mid + 1;
        }
        target = lo;
    }
    function cancelDrag() {
        if (!dragging) return;
        dragging = false;
        target = -1;
        if (visible) reveal();
    }
    readonly property real tick: 18 * zoom
    function reveal() {
        Qt.callLater(positionSelected);
    }
    function positionSelected() {
        if (dragging) return;
        scroll.stop();
        track.forceLayout();
        const item = blocks.itemAt(strip.editor.shown);
        if (!item) return;
        if (item.x < film.contentX)
            film.contentX = item.x;
        else if (item.x + item.width > film.contentX + film.width)
            film.contentX = item.x + item.width - film.width;
        film.returnToBounds();
    }
    Connections {
        target: strip.editor
        function onShownChanged() { strip.reveal(); }
    }
    onZoomChanged: reveal()
    onWidthChanged: reveal()
    onVisibleChanged: if (!visible) cancelDrag()
    EdgeScroll {
        view: film
        horizontal: true
        dragging: strip.dragging && strip.target >= 0
        pointer: strip.pointer.x
        edge: 24
        speed: 600
        onAdvanced: strip.aim()
    }
    Cap {
        objectName: "playDraft"
        width: 107
        height: 54
        latched: strip.editor.playing
        text: latched ? "Stop" : "Play"
        hint: latched ? "Stop playback at this frame (Space or Escape)."
                      : strip.editor.destination + " · Play from the selected frame (Space)."
        onClicked: strip.editor.play()
    }
    Well {
        x: 116
        width: parent.width - x
        height: 59
        base: "#0d171a"
        ScrollSurface {
            id: scroll
            view: film
            anchors.fill: film
            z: 1
            horizontal: true
            blocked: strip.dragging
        }
        Flickable {
            id: film
            objectName: "frameTimeline"
            anchors.fill: parent
            anchors.margins: 5
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: track.width
            onContentWidthChanged: strip.reveal()
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            C.ScrollBar.horizontal: C.ScrollBar {
                policy: size < 1 ? C.ScrollBar.AlwaysOn : C.ScrollBar.AlwaysOff
                height: 7
                padding: 0
                contentItem: Rectangle { radius: 3; color: "#acbbc5" }
                background: Rectangle { color: "#101417" }
            }
            Row {
                id: track
                spacing: 4
                Repeater {
                    id: blocks
                    model: strip.editor.frames.length
                    Item {
                        id: block
                        required property int index
                        readonly property var frame: strip.editor.frames[index]
                        readonly property bool selected: strip.editor.shown === index
                        readonly property int ticks: drag.inMotion && drag.resizing ? drag.ticks : frame?.length ?? 1
                        width: Math.min(740, Math.max(70, Math.round(ticks * strip.tick)))
                        height: 40
                        Cap {
                            id: tile
                            objectName: "frame_" + block.index
                            anchors.fill: parent
                            latched: block.selected
                            down: pressed || drag.pressed
                            text: "Frame " + (block.index + 1)
                            hint: text + " · " + block.ticks + " ticks · " + strip.editor.curveNames[strip.editor.curves.indexOf(block.frame?.curve)]
                                + "\nDrag to move. Ctrl+C copies and Ctrl+V inserts after the selected frame."
                            onClicked: strip.editor.select(block.index)
                            contentItem: Item {
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: grip.left
                                    anchors.top: parent.top
                                    height: 6
                                    color: block.frame?.color ?? "transparent"
                                    radius: 2
                                    Row {
                                        spacing: 1
                                        Repeater {
                                            model: Array.from(new Set(Object.values(block.frame?.keys ?? {}))).slice(0, 5)
                                            Rectangle {
                                                required property string modelData
                                                width: 6
                                                height: 6
                                                color: modelData
                                            }
                                        }
                                    }
                                }
                                Ink {
                                    y: 6
                                    height: parent.height - 6
                                    width: parent.width - 14
                                    color: tile.ink
                                    font.pixelSize: 13
                                    horizontalAlignment: Text.AlignHCenter
                                    text: (block.index + 1) + (width > 66 ? "  ·  " + block.ticks : "")
                                }
                                Item {
                                    id: grip
                                    objectName: "frameGrip_" + block.index
                                    width: 15
                                    height: parent.height
                                    anchors.right: parent.right
                                    Repeater {
                                        model: 2
                                        Rectangle {
                                            required property int index
                                            width: 1
                                            height: 18
                                            x: 6 + 4 * index
                                            anchors.verticalCenter: grip.verticalCenter
                                            color: tile.ink
                                        }
                                    }
                                }
                            }
                            MouseArea {
                                id: drag
                                anchors.fill: parent
                                preventStealing: true
                                hoverEnabled: true
                                property bool resizing: false
                                property bool moving: false
                                readonly property bool inMotion: pressed && strip.dragging && moving
                                property real start
                                property int ticks
                                readonly property bool edge: !strip.editor.playing && mouseX >= width - 20
                                cursorShape: (pressed ? resizing : edge) ? Qt.SizeHorCursor
                                             : inMotion ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                                onPressed: event => {
                                    scroll.stop();
                                    strip.forceActiveFocus(Qt.MouseFocusReason);
                                    resizing = edge;
                                    ticks = block.frame.length;
                                    start = event.x;
                                    moving = false;
                                    strip.dragging = true;
                                }
                                onPositionChanged: event => {
                                    if (!pressed || !strip.dragging || strip.editor.playing)
                                        return;
                                    const dx = event.x - start;
                                    if (!moving && Math.abs(dx) < Application.styleHints.startDragDistance)
                                        return;
                                    moving = true;
                                    if (resizing) {
                                        ticks = Math.max(1, Math.min(1000, block.frame.length + Math.round(dx / strip.tick)));
                                    } else {
                                        strip.pointer = tile.mapToItem(film, event.x, event.y);
                                        strip.aim();
                                    }
                                }
                                onReleased: event => {
                                    if (!strip.dragging) return;
                                    strip.dragging = false;
                                    if (!moving)
                                        strip.editor.select(block.index);
                                    else if (resizing)
                                        strip.editor.resizeFrame(block.index, ticks);
                                    else
                                        strip.editor.move(block.index, strip.target);
                                    moving = false;
                                    strip.target = -1;
                                }
                                onCanceled: {
                                    moving = false;
                                    strip.cancelDrag();
                                }
                            }
                        }
                        Rectangle {
                            visible: strip.target === block.index
                            anchors.fill: parent
                            radius: 5
                            color: "transparent"
                            border.width: 2
                            border.color: "#ff9844"
                        }
                    }
                }
            }
        }
    }
    Row {
        y: 65
        spacing: 6
        enabled: !strip.editor.playing
        Cap {
            objectName: "addFrame"
            text: "New frame"
            width: 116
            height: 38
            enabled: strip.editor.canAdd
            hint: strip.editor.playing ? "Stop playback to edit frames."
                  : enabled ? "Add a cyan frame at the end. Use Fill frame to apply the brush color." : "An animation can have up to 256 frames."
            onClicked: strip.editor.insert(strip.editor.blank(), strip.editor.frames.length)
        }
        Cap {
            objectName: "duplicateFrame"
            text: "Duplicate"
            height: 38
            enabled: strip.editor.canAdd
            hint: strip.editor.playing ? "Stop playback to edit frames."
                  : enabled ? "Copy this frame, its timing and its transition after the selection." : "An animation can have up to 256 frames."
            onClicked: strip.editor.insert(strip.editor.current)
        }
        Cap {
            objectName: "removeFrame"
            text: "Delete"
            height: 38
            width: 89
            enabled: strip.editor.frames.length > 2
            hint: strip.editor.playing ? "Stop playback to edit frames."
                  : enabled ? "Remove the selected frame (Delete or Backspace)." : "An animation needs at least two frames."
            onClicked: strip.editor.remove()
        }
        Cap {
            objectName: "earlierFrame"
            text: "Move left"
            width: 103
            height: 38
            enabled: strip.editor.index > 0
            hint: strip.editor.playing ? "Stop playback to edit frames."
                  : enabled ? "Move this frame one position to the left." : "This is the first frame."
            onClicked: strip.editor.move(strip.editor.index, strip.editor.index - 1)
        }
        Cap {
            objectName: "laterFrame"
            text: "Move right"
            width: 103
            height: 38
            enabled: strip.editor.index + 1 < strip.editor.frames.length
            hint: strip.editor.playing ? "Stop playback to edit frames."
                  : enabled ? "Move this frame one position to the right." : "This is the last frame."
            onClicked: strip.editor.move(strip.editor.index, strip.editor.index + 1)
        }
    }
    Ink {
        x: 565
        y: 65
        height: 38
        width: 177
        horizontalAlignment: Text.AlignHCenter
        display: true
        font.pixelSize: 14
        text: "Frame " + (strip.editor.shown + 1) + " / " + strip.editor.frames.length
    }
    Row {
        anchors.right: parent.right
        y: 65
        spacing: 5
        Cap {
            objectName: "zoomOut"
            symbol: "−"
            width: 47
            height: 38
            enabled: strip.zoom > .5
            hint: "Zoom out on the timeline."
            onClicked: strip.zoom -= .25
        }
        Ink {
            width: 66
            height: 38
            horizontalAlignment: Text.AlignHCenter
            text: Math.round(strip.zoom * 100) + "%"
        }
        Cap {
            objectName: "zoomIn"
            symbol: "+"
            width: 47
            height: 38
            enabled: strip.zoom < 3
            hint: "Zoom in on the timeline."
            onClicked: strip.zoom += .25
        }
    }
}

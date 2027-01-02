pragma ComponentBehavior: Bound
import QtQuick
import "Keys.js" as Legends

Rectangle {
    id: board
    required property Session session
    readonly property string paintOwner: session.lockOwner("baseColor")
    readonly property string blockOwner: session.lockOwner("block:A")
    required property real brightness
    required property real wave
    required property string mode
    required property color accent
    required property int decay
    readonly property string pattern: session.pattern
    property var blockEditor: null
    property var draftEditor: null
    property string brushing: ""
    property bool patternMoving: false
    property var gameColors: null
    signal gameKey(string code)
    property string powerPreview: ""
    property var previewSelection: null
    property bool saverAnimated: false
    readonly property bool animated: powerPreview ? saverAnimated : !gameColors && brightness > 0 && patternMoving
    property var frame: ({})
    property bool covered: false
    property bool allowSelection: false
    property bool allowSampling: false
    property bool commandSelection: false
    signal colorPicked(string value)
    readonly property bool mainPreview: !blockEditor && !draftEditor && !gameColors
    function sampleFrame() {
        const next = session.host.animation();
        frame = next.colors ?? {};
        return next.delay ?? 0;
    }
    function restart() {
        if (!mainPreview)
            return;
        const wasActive = clock.active;
        if (powerPreview)
            saverAnimated = session.host.previewPower(session.edits, session.resolved, session.power, powerPreview, session.layoutCode);
        else if (pattern !== "fixed" && pattern !== "off")
            patternMoving = session.host.previewPattern(session.edits, session.resolved, session.layoutCode);
        else {
            session.host.stopPreview();
            patternMoving = false;
            frame = {};
            return;
        }
        // Becoming active already samples once. A second call here
        // would advance the audio and screen filters twice.
        if (!animated)
            sampleFrame();
        else if (wasActive && clock.active)
            clock.resample();
    }
    // Initial bindings settle before the first preview. Later, a single edit
    // can change several inputs. Sample their final values together.
    property bool previewReady: false
    Component.onCompleted: {
        previewReady = true;
        restart();
    }
    function schedulePreview() {
        if (previewReady && mainPreview)
            refresh.restart();
    }
    // A panel can unload in the same turn. Keep the pending callback owned
    // by this board so it cannot sample the replacement's preview.
    Timer { id: refresh; interval: 0; onTriggered: board.restart() }
    onPatternChanged: {
        if (pattern === "off")
            clear();
        schedulePreview();
    }
    onBrightnessChanged: if (!brightness) clear()
    onVisibleChanged: if (!visible) clear()
    onPowerPreviewChanged: { clear(); schedulePreview(); }
    Connections {
        target: board.session
        function onLayoutCodeChanged() { board.clear(); board.schedulePreview(); }
        function onEditsChanged() { board.schedulePreview(); }
        function onSelectedUidChanged() { if (board.mainPreview) { board.session.host.stopPreview(); board.schedulePreview(); } }
        function onCurrentChanged() { if (board.mainPreview) { board.session.host.stopPreview(); board.schedulePreview(); } }
        function onPowerChanged() { if (board.powerPreview) board.schedulePreview(); }
    }
    PreviewClock {
        id: clock
        active: board.mainPreview && !board.covered && board.animated && board.visible
                && !!board.Window.window?.visible && board.Window.window?.visibility !== Window.Minimized
        sample: board.sampleFrame
    }
    property real ripple: -1
    property point origin
    readonly property var caps: ({})
    function strike(code, hold = false) {
        const cap = caps[code];
        if (!cap || !cap.reactive || mode === "off" || pattern === "off" || !brightness)
            return false;
        if (mode === "echo")
            cap.echo(hold);
        else if (mode === "ripple") {
            origin = cap.center;
            spread.restart();
        }
        return true;
    }
    function preview(key, down) {
        const code = Legends.legend(key);
        if (down)
            strike(code, true);
        else if (caps[code])
            caps[code].keyDown = false;
    }
    function clear() {
        spread.stop();
        for (const name in caps)
            caps[name].rest();
    }
    onModeChanged: clear()
    NumberAnimation on ripple {
        id: spread
        running: false
        from: 0
        to: 22
        duration: board.decay
        onStopped: board.ripple = -1
    }
    property real unit: (width - 32) / 18.4
    height: unit * 6.35 + 50
    radius: 12
    border.color: "#080b0e"
    border.width: 2
    gradient: Gradient {
        GradientStop {
            position: 0
            color: "#717a80"
        }
        GradientStop {
            position: .012
            color: "#323940"
        }
        GradientStop {
            position: .07
            color: "#262c34"
        }
        GradientStop {
            position: .955
            color: "#181e24"
        }
        GradientStop {
            position: .967
            color: "#373e45"
        }
        GradientStop {
            position: .982
            color: "#111519"
        }
        GradientStop {
            position: 1
            color: "#080b0e"
        }
    }
    KeyboardControls {
        x: field.x
        y: 4
        width: board.width - 2 * x
        height: field.y - y
        unit: board.unit
        session: board.session
        blocking: !!board.blockEditor
    }
    Item {
        id: field
        x: 16
        y: 32
        function keyAt(event) {
            const p = mapFromItem(board, event.x, event.y);
            return (childAt(p.x, p.y) as KeyboardKey)?.keyId ?? "";
        }
        Repeater {
            model: board.session.lamps
            onItemAdded: (index, item) => board.caps[(item as KeyboardKey).keyId] = item
            onItemRemoved: (index, item) => {
                const code = (item as KeyboardKey).keyId;
                if (board.caps[code] === item)
                    delete board.caps[code];
            }
            delegate: KeyboardKey {
                id: button
                unit: board.unit
                latched: blocked && !fixedBlock
                muted: !!guard && !configurable && !fixedBlock
                markerColor: board.gameColors || board.powerPreview ? "transparent"
                    : storedHere ? "#ffad58" : own || inheritedPaint ? "#a7b7bf" : "transparent"
                readonly property point center: Qt.point(modelData.x + modelData.w / 2, modelData.y + (modelData.h ?? 1) / 2)
                readonly property real distance: Math.hypot(center.x - board.origin.x, center.y - board.origin.y)
                property real pulse: 0
                // The four media keys respond to Echo. Typing waves and
                // game damage stay on the typing field, as in effects.cpp.
                readonly property bool reactive: !round || (keyId !== "BRIGHTNESS" && board.mode === "echo")
                readonly property real reaction: round || board.ripple < 0 ? pulse : Math.max(0, 1 - Math.abs(distance - board.ripple) / 2.4)
                property bool keyDown: false
                readonly property bool held: keyDown || (pressed && reactive && board.mode === "echo" && !guard
                    && !board.draftEditor && !board.powerPreview && board.pattern !== "off" && board.brightness > 0)
                onHeldChanged: {
                    if (held) {
                        fade.stop();
                        pulse = 1;
                    } else {
                        fade.restart();
                    }
                }
                function echo(hold) {
                    if (hold)
                        keyDown = true;
                    else if (!held)
                        fade.restart();
                }
                function rest() {
                    keyDown = false;
                    fade.stop();
                    pulse = 0;
                }
                NumberAnimation on pulse {
                    id: fade
                    from: 1
                    to: 0
                    duration: board.decay
                    running: false
                }
                readonly property var guard: board.blockEditor
                readonly property string blockField: "block:" + keyId
                fixedBlock: !!guard && modelData.block === "fixed"
                readonly property bool blocked: fixedBlock || (!!guard && !!board.session.edits[blockField])
                readonly property bool configurable: !!guard && modelData.block === "editable" && (blocked || !guard.unavailable.includes(keyId))
                readonly property bool previewOnly: round && (board.commandSelection || (!!board.gameColors && !board.draftEditor))
                // One tab stop for the entire physical map. Only Game Mode
                // gives the individual keys keyboard focus.
                focusPolicy: !guard ? Qt.StrongFocus : !configurable ? Qt.NoFocus
                    : guard.tabKey === keyId ? Qt.StrongFocus : Qt.ClickFocus
                onActiveFocusChanged: if (activeFocus && guard && configurable) guard.cursor = keyId
                Keys.onPressed: event => {
                    if (guard && configurable)
                        event.accepted = guard.navigate(button, event);
                }
                selected: guard ? visualFocus && configurable : board.draftEditor ? board.draftEditor.selection.includes(keyId)
                    : !board.gameColors && !board.powerPreview
                        && (range.visible ? range.keys : board.previewSelection ?? board.session.selection).includes(keyId)
                readonly property string settingName: guard ? blockField : "k:" + keyId
                readonly property bool own: button.settingName in board.session.local
                readonly property bool storedHere: (board.session.selectedUid + "/" + button.settingName) in board.session.stored
                readonly property string lockProfile: guard ? board.blockOwner : board.paintOwner
                readonly property string ownershipHint: {
                    if (board.gameColors || board.powerPreview || board.draftEditor) return "";
                    if (lockProfile && lockProfile !== board.session.profile.title)
                        return "Edits apply to " + lockProfile + "." + (storedHere ? " Hidden edit in " + board.session.profile.title + " · see Changes." : "");
                    return storedHere ? "Customized in " + board.session.profile.title + "." : "";
                }
                readonly property bool inheritedPaint: guard ? !own && blocked && !fixedBlock : !own && ("k:" + keyId) in board.session.defaultsForUnit
                readonly property string source: !own && board.session.resolved.categories["k:" + keyId]
                    ? board.session.categoryName("cmdColor:" + board.session.resolved.categories["k:" + keyId]) + " command lighting" : board.session.source("k:" + keyId)
                readonly property string hex: guard ? (fixedBlock ? "#ffcd78" : blocked ? "#ff8156" : "#000000")
                    : board.draftEditor ? board.gameColors?.[keyId] ?? "#000000"
                    : board.pattern === "off" ? "#000000" : board.gameColors?.[keyId] ?? board.frame[keyId] ?? board.session.keyColor(keyId)
                readonly property real flare: round || board.wave < 0 ? 0 : board.session.host.damage(center.x, board.wave)
                readonly property bool colored: hex !== "" && hex !== "#000000"
                power: (board.powerPreview ? 1 : board.brightness / 100) * (colored ? 1 : Math.max(flare, reaction))
                readonly property color typingColor: pulse > 0 && colored
                    ? board.session.host.echoColor(hex, board.accent, pulse)
                    : Qt.tint(colored ? hex : board.accent, Qt.alpha(board.accent, reaction))
                glow: Qt.tint(typingColor, Qt.alpha("#ff3834", flare))
                objectName: (guard ? "blockKey_" : board.draftEditor ? "frameKey_" : board.gameColors ? "preview_" : "key_") + keyId
                down: guard ? configurable && pressed : board.draftEditor ? board.brushing === keyId : !previewOnly && pressed
                readonly property string actions: board.session.byKey[keyId]?.join(", ") ?? ""
                readonly property string blockHint: !guard ? "" : round && modelData.block !== "editable"
                    ? name + (fixedBlock ? " · Always blocked in Game Mode." : " · No Game Mode setting.")
                    : guard.description(modelData)
                readonly property string hint: (guard ? blockHint
                    : board.commandSelection ? name + (actions ? " · " + actions : "")
                      + (round ? "\nLighting only." : "\nClick or drag to select. Shift adds keys. Ctrl+click toggles one.")
                    : board.draftEditor || board.powerPreview || board.gameColors ? name + " · " + hex.toUpperCase()
                    : name + (actions ? " · " + actions : "") + " · " + board.session.keyColor(keyId).toUpperCase() + " · " + source
                      + (board.allowSelection ? "\nClick or drag to select. Shift adds keys. Ctrl+click toggles one." : "")
                      + "\n" + (own ? "Right-click to clear this key’s color." : "Click to edit. Ctrl+click to select several."))
                    + (ownershipHint ? "\n" + ownershipHint : "")
                    + (board.allowSampling ? "\nAlt+click to sample this key’s color." : "")
                Accessible.name: guard ? blockHint : name + " " + (actions || board.session.commands(keyId).map(c => c.action).join(", "))
                Accessible.description: ownershipHint
                Help { text: button.hint }
                TapHandler {
                    enabled: !board.commandSelection && !board.powerPreview && !board.draftEditor && !board.gameColors
                        && (!button.guard || button.modelData.block === "editable")
                    acceptedButtons: Qt.RightButton
                    onTapped: {
                        if (button.guard)
                            board.session.change(button.blockField, undefined);
                        else
                            board.session.clearFields(["k:" + button.keyId]);
                    }
                }
                property int selectionModifiers: Qt.NoModifier
                onCanceled: selectionModifiers = Qt.NoModifier
                TapHandler {
                    enabled: !button.guard && !board.draftEditor && !board.gameColors && !board.powerPreview && !button.previewOnly
                    acceptedButtons: Qt.LeftButton
                    onEnabledChanged: if (!enabled) button.selectionModifiers = Qt.NoModifier
                    onPressedChanged: if (pressed) button.selectionModifiers = point.modifiers
                }
                onHoveredChanged: {
                    if (board.draftEditor || guard || board.gameColors) return;
                    if (hovered)
                        board.session.hover = keyId;
                    else if (board.session.hover === keyId)
                        board.session.hover = "";
                }
                onClicked: {
                    if (guard) {
                        if (configurable)
                            board.session.change(blockField, !blocked);
                        return;
                    }
                    if (board.powerPreview || board.draftEditor || previewOnly) return;
                    if (board.gameColors) {
                        board.gameKey(keyId);
                        return;
                    }
                    board.session.select(keyId, !!(selectionModifiers & Qt.ControlModifier),
                        !!(selectionModifiers & Qt.ShiftModifier));
                    selectionModifiers = Qt.NoModifier;
                    if (board.mode !== "echo")
                        board.strike(keyId);
                }
                HoverHandler {
                    cursorShape: board.powerPreview || button.previewOnly || (button.guard && !button.configurable)
                        ? Qt.ArrowCursor : Qt.PointingHandCursor
                }
            }
        }
    }
    // Wait for the platform drag threshold. A click still belongs to the
    // original key. Only publish a selection on an uninterrupted release.
    DragHandler {
        id: marquee
        target: null
        enabled: board.allowSelection
        acceptedButtons: Qt.LeftButton
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        cursorShape: Qt.CrossCursor
        property point origin
        property bool armed: false
        property bool extending: false
        readonly property bool drawing: active && armed
        function intersecting(end) {
            const left = Math.min(origin.x, end.x) - field.x;
            const top = Math.min(origin.y, end.y) - field.y;
            const right = Math.max(origin.x, end.x) - field.x;
            const bottom = Math.max(origin.y, end.y) - field.y;
            const keys = new Set(extending ? board.session.selection : []);
            for (const cap of Object.values(board.caps)) {
                if (!(board.commandSelection && cap.round) && cap.intersects(left, top, right, bottom))
                    keys.add(cap.keyId);
            }
            return keys.size ? Array.from(keys) : board.session.selection;
        }
        onGrabChanged: (transition, point) => {
            if (transition === PointerDevice.GrabPassive) {
                extending = !!(centroid.modifiers & (Qt.ShiftModifier | Qt.ControlModifier));
                origin = centroid.position;
                armed = !(board.allowSampling && (centroid.modifiers & Qt.AltModifier));
            } else if (transition === PointerDevice.UngrabExclusive) {
                if (armed && enabled && point.state === EventPoint.Released) {
                    const selection = intersecting(board.mapFromItem(null, point.scenePosition));
                    if (selection.length) board.session.selectKeys(selection);
                }
                armed = false;
            } else if (transition === PointerDevice.CancelGrabExclusive) {
                armed = false;
            }
        }
        onEnabledChanged: if (!enabled) armed = false
    }
    Connections {
        target: board.session
        enabled: marquee.armed || sampler.sourceKey !== ""
        function onSelectedUidChanged() { marquee.armed = false; sampler.sourceKey = ""; }
        function onCurrentChanged() { marquee.armed = false; sampler.sourceKey = ""; }
    }
    readonly property bool selectingRange: marquee.drawing
    function cancelRange() { marquee.armed = false; }
    Rectangle {
        id: range
        objectName: "keyMarquee"
        readonly property var keys: visible ? marquee.intersecting(end) : []
        visible: marquee.drawing
        readonly property point end: marquee.drawing ? Qt.point(
            Math.max(0, Math.min(board.width, marquee.centroid.position.x)),
            Math.max(0, Math.min(board.height, marquee.centroid.position.y))) : marquee.origin
        x: Math.min(marquee.origin.x, end.x)
        y: Math.min(marquee.origin.y, end.y)
        width: Math.max(1, Math.abs(end.x - marquee.origin.x))
        height: Math.max(1, Math.abs(end.y - marquee.origin.y))
        color: "#3394eed8"
        border.color: "#94eed8"
        radius: 3
    }
    MouseArea {
        anchors.fill: parent
        enabled: !!board.draftEditor && !board.draftEditor.playing
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true
        cursorShape: Qt.CrossCursor
        function brush(event) {
            const code = field.keyAt(event);
            if (code && code !== board.brushing)
                board.draftEditor.touchKey(code);
            board.brushing = code;
        }
        onPressed: event => {
            board.draftEditor.beginStroke(event.button === Qt.RightButton,
                !!(event.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)));
            brush(event);
        }
        onPositionChanged: event => { if (pressed) brush(event); }
        onReleased: { board.brushing = ""; board.draftEditor.endStroke(); }
        onCanceled: { board.brushing = ""; board.draftEditor?.endStroke(); }
    }
    // Take the press before a brush stroke or selection can begin. A
    // cancelled gesture must never fall through to the underlying key.
    MouseArea {
        id: sampler
        anchors.fill: parent
        enabled: board.allowSampling
        preventStealing: true
        property string sourceKey: ""
        readonly property var sourceFrame: board.draftEditor?.current
        onSourceFrameChanged: sourceKey = ""
        onEnabledChanged: if (!enabled) sourceKey = ""
        onPressed: event => {
            event.accepted = !!(event.modifiers & Qt.AltModifier);
            sourceKey = event.accepted ? field.keyAt(event) : "";
        }
        onCanceled: sourceKey = ""
        onReleased: event => {
            const code = sourceKey;
            sourceKey = "";
            if (code && code === field.keyAt(event))
                board.colorPicked(board.draftEditor ? board.draftEditor.colors[code] : board.session.keyColor(code));
        }
    }
}

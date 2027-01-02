pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

FloatingPanel {
    id: panel
    required property Session session
    signal brushColor(string color)
    signal macroColor(string color)
    property string field
    property string unit
    property int editing
    property string recipient
    property string issue
    readonly property bool draftOnly: field === "frameBrush" || field === "macroColor"
    readonly property string owner: draftOnly ? session.title(field) : field === "idleColor"
        ? session.selectedDevice.name : session.lockOwner(field) || session.profile.title
    readonly property bool sameTarget: unit === session.selectedDevice.uid && editing === session.current && recipient === owner
    readonly property bool failed: session.host.saveFailed
    property var targets: []
    readonly property bool multi: targets.length > 1
    property real hue
    property real saturation
    property real light
    readonly property color draft: Qt.hsva(hue, saturation, light, 1)
    readonly property string hex: draft.toString().toLowerCase()
    // Preview the value a click will commit without rewriting the focused
    // field while the user is still typing (e.g. three of six hex digits).
    readonly property string candidate: {
        if (!visible)
            return hex;
        if (hexEntry.activeFocus)
            return hexEntry.acceptableInput ? hexEntry.normalized() : "";
        for (let i = 0; i < channels.count; ++i) {
            const channel = channels.itemAt(i);
            if (channel?.editing)
                return channel.editedColor();
        }
        return hex;
    }
    readonly property bool saved: session.host.swatches.includes(candidate)
    property var sourceFrame: null
    property bool picking: false
    readonly property bool keyboard: session.selectedDevice.page === 0
    function keyColor(code) {
        return sourceFrame ? (sourceFrame.keys?.[code] ?? sourceFrame.color) : session.keyColor(code);
    }
    readonly property var counts: {
        const tally = {};
        if (keyboard && visible)
            for (const row of session.colorsByKey(sourceFrame))
                tally[row.hex] = row.keys.length;
        return tally;
    }
    readonly property var used: {
        const colors = new Set(Object.keys(counts));
        if (sourceFrame || !keyboard)
            return Array.from(colors);
        if (session.edits.typing !== "off")
            colors.add(session.edits[session.typingPress]);
        if (session.edits.pattern === "starlight")
            colors.add(session.edits.starColor);
        if (["scanner", "dual"].includes(session.edits.pattern))
            colors.add(session.edits.patternColor);
        return Array.from(colors);
    }
    function select(color: color) {
        if (color.hsvHue >= 0)
            hue = color.hsvHue;
        saturation = color.hsvSaturation;
        light = color.hsvValue;
    }
    function edit(name, value) {
        picking = false;
        issue = "";
        panel.field = name;
        recipient = owner;
        bank.showingSaved = false;
        targets = name.startsWith("k:") ? session.selection.slice() : [];
        unit = session.selectedDevice.uid;
        editing = session.current;
        select(value);
        open();
    }
    function saveSwatch(value, keep) {
        if (!session.host.setSwatch(value, keep)) {
            issue = session.host.error || "Couldn’t update saved colors.";
            return;
        }
        issue = "";
        bank.showingSaved = true;
    }
    function applyColor() {
        const value = candidate;
        if (!sameTarget || !value)
            return;
        if (field === "frameBrush")
            brushColor(value);
        else if (field === "macroColor")
            macroColor(value);
        else {
            const accepted = field === "idleColor" ? session.setPower("color", value)
                : multi ? session.paintKeys(targets, value) : session.change(field, value);
            if (!accepted) {
                issue = session.host.error || "Couldn’t apply this color. Check the target and try again.";
                return;
            }
        }
        close();
    }
    width: 470
    height: 494
    onAboutToHide: bank.dragging = ""
    contentItem: Item {
        Ink {
            width: 280
            height: 28
            Help { text: parent.truncated ? parent.text : "" }
            text: panel.multi ? panel.targets.length + " keys" : panel.session.title(panel.field)
            font.pixelSize: 18
            display: true
        }
        Rectangle {
            x: 292
            width: 52
            height: 24
            color: panel.candidate || panel.hex
            radius: 4
            border.color: "#1a2025"
        }
        HexField {
            id: hexEntry
            objectName: "mixHex"
            anchors.right: parent.right
            width: 90
            height: 28
            value: panel.hex
            preview: true
            onEntered: hex => panel.select(hex)
        }
        Rectangle {
            id: plane
            objectName: "colorPlane"
            visible: !panel.picking
            y: 40
            width: 252
            height: 148
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "white" }
                GradientStop { position: 1; color: Qt.hsva(panel.hue, 1, 1, 1) }
            }
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0; color: "transparent" }
                    GradientStop { position: 1; color: "#000000" }
                }
            }
            Rectangle {
                x: panel.saturation * plane.width - 6
                y: (1 - panel.light) * plane.height - 6
                width: 12
                height: 12
                radius: 6
                color: "transparent"
                border.width: 2
                border.color: panel.light > .6 ? "#151b21" : "#ffffff"
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.CrossCursor
                function pickPoint(p) {
                    panel.saturation = Math.max(0, Math.min(1, p.x / width));
                    panel.light = Math.max(0, Math.min(1, 1 - p.y / height));
                }
                onPressed: p => pickPoint(p)
                onPositionChanged: p => pickPoint(p)
            }
        }
        C.Slider {
            id: hueSlider
            objectName: "mixerHue"
            visible: !panel.picking
            y: 195
            width: plane.width
            height: 26
            value: panel.hue
            Accessible.name: "Hue"
            onMoved: panel.hue = value
            background: Rectangle {
                radius: 4
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "#ff0000" }
                    GradientStop { position: .16667; color: "#ffff00" }
                    GradientStop { position: .33333; color: "#00ff00" }
                    GradientStop { position: .5; color: "#00ffff" }
                    GradientStop { position: .66667; color: "#0000ff" }
                    GradientStop { position: .83333; color: "#ff00ff" }
                    GradientStop { position: 1; color: "#ff0000" }
                }
            }
            handle: Rectangle {
                x: hueSlider.leftPadding + hueSlider.visualPosition * (hueSlider.availableWidth - width)
                width: 8
                height: parent.height
                radius: 3
                border.color: "#11171e"
                color: "#ede8d8"
            }
        }
        Repeater {
            id: channels
            model: ["Red", "Green", "Blue"]
            Item {
                id: channel
                visible: !panel.picking
                required property int index
                required property string modelData
                readonly property int level: parseInt(panel.hex.slice(index * 2 + 1, index * 2 + 3), 16) || 0
                readonly property bool editing: number.activeFocus
                function editedColor() {
                    return number.acceptableInput
                        ? replaceLevel(Number.fromLocaleString(Qt.locale(number.validator.locale), number.text)) : "";
                }
                function replaceLevel(value) {
                    const offset = index * 2 + 1;
                    const digits = Math.round(value).toString(16).padStart(2, "0");
                    return panel.hex.slice(0, offset) + digits + panel.hex.slice(offset + 2);
                }
                x: 272
                y: 35 + index * 64
                width: 166
                height: 60
                Ink { text: channel.modelData; height: 26; stamp: true }
                C.TextField {
                    id: number
                    objectName: "rgb_" + channel.index
                    anchors.right: parent.right
                    height: 27
                    width: 58
                    Accessible.name: channel.modelData
                    validator: IntValidator { bottom: 0; top: 255 }
                    color: acceptableInput ? "#e4eded" : "#ffb789"
                    Help { text: channel.modelData + " · Enter a value from 0 to 255." }
                    padding: 4
                    horizontalAlignment: TextInput.AlignHCenter
                    background: Well { radius: 4 }
                    text: channel.level
                    onActiveFocusChanged: {
                        if (activeFocus)
                            selectAll();
                        else if (!acceptableInput)
                            text = Qt.binding(() => channel.level);
                    }
                    onEditingFinished: {
                        if (acceptableInput)
                            panel.select(channel.editedColor());
                        text = Qt.binding(() => channel.level);
                    }
                }
                Fader {
                    objectName: "channelLevel_" + channel.index
                    valueLabel: number
                    y: 26
                    height: 35
                    width: parent.width
                    to: 255
                    accent: ["#ff7278", "#83dc9a", "#86bfff"][channel.index]
                    destination: JSON.stringify([panel.unit, panel.editing, panel.recipient, panel.field, channel.index])
                    acceptedValue: channel.level
                    Accessible.name: channel.modelData
                    onCommit: value => panel.select(channel.replaceLevel(value))
                }
            }
        }
        Loader {
            active: panel.picking
            y: 35
            width: parent.width
            height: 202
            sourceComponent: Item {
                id: board
                readonly property real unit: width / 18.4
                Ink {
                    height: 23
                    width: parent.width
                    text: panel.sourceFrame ? "Pick a key from the current frame" : "Pick a key from this profile"
                    color: "#d2dce0"
                    font.pixelSize: 14
                }
                Repeater {
                    model: panel.session.lamps
                    delegate: KeyboardKey {
                        id: key
                        readonly property string value: panel.keyColor(keyId)
                        objectName: "pickKey_" + keyId
                        unit: board.unit
                        y: 50 + row
                        swatch: true
                        glow: value
                        Accessible.name: name + " " + value
                        Help { text: "Sample " + key.name + " · " + key.value.toUpperCase() }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        onClicked: {
                            panel.select(value);
                            panel.picking = false;
                            pick.forceActiveFocus(Qt.TabFocusReason);
                        }
                    }
                }
            }
        }
        ColorBank {
            id: bank
            y: 241
            width: parent.width
            height: 124
            session: panel.session
            keyboard: panel.keyboard
            frame: !!panel.sourceFrame
            boundary: panel.background
            counts: panel.counts
            hex: panel.candidate || panel.hex
            used: panel.used
            onChosen: value => {
                panel.select(value);
                panel.picking = false;
            }
            onRemoveSwatch: value => panel.saveSwatch(value, false)
            onFailed: message => panel.issue = message
        }
        Trim { y: 372 }
        Ink {
            objectName: "mixerStatus"
            y: 377
            height: 34
            width: panel.failed ? 333 : parent.width
            font.pixelSize: 14
            color: panel.failed || panel.issue || !panel.sameTarget || !panel.candidate ? "#ffb789" : "#d2dce0"
            text: panel.failed ? "Unsaved changes. Check storage and retry."
                : !panel.sameTarget ? "Target changed. Reopen the mixer to edit it."
                : panel.issue || (bank.dragging ? "Release outside to remove " + bank.dragging.toUpperCase()
                : !hexEntry.acceptableInput ? "Enter three or six hex digits."
                : !panel.candidate ? "Enter an RGB value from 0 to 255."
                : bank.saved ? "Saved colors are shared. Cancel keeps palette changes."
                : panel.draftOnly ? "Apply updates the draft." : "Apply to " + panel.recipient)
            Help { text: panel.failed ? panel.session.host.error : parent.truncated ? parent.text : "" }
        }
        Cap {
            objectName: "retryMixerSave"
            anchors.right: parent.right
            y: 377
            height: 34
            width: 102
            visible: panel.failed
            text: "Retry save"
            hint: panel.session.host.error
            onClicked: panel.session.host.retrySave()
        }
        Row {
            y: 416
            spacing: 8
            Cap {
                objectName: "favoriteColor"
                text: panel.saved ? "Remove swatch" : "Save swatch"
                width: panel.keyboard ? 128 : 146
                enabled: panel.session.host.settingsReady && panel.candidate !== ""
                onClicked: panel.saveSwatch(panel.candidate, !panel.saved)
                hint: "Edit your shared palette. This does not change the lighting."
            }
            Cap {
                id: pick
                objectName: "pickKeyColor"
                visible: panel.keyboard
                text: "Pick key"
                width: 91
                latched: panel.picking
                hint: panel.picking ? "Return to the color controls without sampling a key."
                    : "Sample a key’s design color. Apply to change the original target."
                onClicked: panel.picking = !panel.picking
            }
            Cap {
                objectName: "cancelColor"
                text: "Cancel"
                width: panel.keyboard ? 77 : 112
                onClicked: panel.close()
            }
            Cap {
                objectName: "useColor"
                width: panel.keyboard ? 122 : 164
                text: "Apply color"
                ivory: enabled
                showHint: enabled
                hint: panel.draftOnly ? "Use this color in the draft." : "Apply to " + panel.recipient
                enabled: panel.sameTarget && panel.candidate !== "" && (panel.draftOnly || panel.session.host.settingsReady)
                onClicked: panel.applyColor()
            }
        }
    }
}

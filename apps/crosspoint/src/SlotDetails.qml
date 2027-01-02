pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: slots
    required property var sheet
    readonly property bool table: sheet.keyboard || sheet.showButtons
    Loader {
        active: slots.sheet.reviewing
        anchors.fill: parent
        sourceComponent: Well {
            id: review
            base: "#152026"
            readonly property var session: slots.sheet.session
            readonly property var fields: slots.sheet.backgroundFields
            Ink {
                objectName: "slotTarget"
                x: 16
                y: 8
                width: parent.width - 32
                height: 35
                font.pixelSize: 17
                text: "Copy background to " + review.session.profile.title
                Help { text: parent.truncated ? parent.text : "" }
            }
            Rectangle { x: 16; y: 48; width: parent.width - 32; height: 1; color: "#405056" }
            Row {
                x: 16
                y: 55
                Ink { width: 186; height: 26; stamp: true; text: "Setting" }
                Ink { width: 147; height: 26; stamp: true; text: "Profile" }
                Ink { height: 26; stamp: true; text: "Onboard" }
            }
            Repeater {
                model: Object.keys(review.fields)
                Row {
                    id: setting
                    required property int index
                    required property string modelData
                    readonly property var before: review.session.edits[modelData]
                    readonly property var after: review.fields[modelData]
                    x: 16
                    y: 84 + 37 * index
                    component Cell: Ink {
                        height: 37
                        width: 147
                        font.pixelSize: 15
                        Help { text: parent.truncated ? parent.text : "" }
                    }
                    Cell { width: 186; text: review.session.title(setting.modelData) }
                    Cell { display: true; text: review.session.format(setting.modelData, setting.before) }
                    Cell {
                        objectName: "slot_" + setting.modelData
                        display: true
                        text: review.session.format(setting.modelData, setting.after)
                        color: review.session.equal(setting.before, setting.after) ? "#b2babe" : "#94eed8"
                    }
                }
            }
            Ink {
                x: 16
                width: parent.width - 32
                y: 276
                height: 35
                font.pixelSize: 14
                color: "#c2c8ca"
                text: review.session.edits.typing !== "off" ?
                    "Typing is on and can override the background color." :
                    "Only the settings shown here are copied."
            }
        }
    }
    Loader {
        active: slots.table && !slots.sheet.reviewing
        anchors.fill: parent
        sourceComponent: Well {
            id: bank
            readonly property int offset: slots.sheet.keyboard ? 42 : 0
            base: "#152026"
            Item {
                visible: slots.sheet.keyboard
                width: parent.width
                height: bank.offset
                Ink {
                    objectName: "keyboardSlotName"
                    x: 16
                    y: 4
                    width: 224
                    height: 36
                    font.pixelSize: 16
                    text: slots.ready ? slots.field("Name") || "Unnamed profile" : "—"
                    Help { text: parent.truncated ? parent.text : "" }
                }
                Ink {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    height: 36
                    y: 4
                    objectName: "keyboardSlotLighting"
                    display: true
                    font.pixelSize: 14
                    text: "Lighting   " + (slots.field("Lighting") || "—")
                    Help { text: "First stored lighting zone. Live lighting can override it." }
                }
                Rectangle { x: 16; y: 41; width: parent.width - 32; height: 1; color: "#405056" }
            }
            Row {
                x: 16
                y: bank.offset + 5
                Ink { width: 101; height: 25; stamp: true; text: slots.sheet.keyboard ? "Position" : "Button" }
                Ink { width: 194; height: 25; stamp: true; text: "Main layer" }
                Ink { height: 25; stamp: true; text: "G-Shift" }
            }
            Rectangle { x: 16; y: bank.offset + 30; width: parent.width - 32; height: 1; color: "#405056" }
            Repeater {
                model: slots.sheet.keyboard ? 12 : 11
                Row {
                    id: entry
                    required property int index
                    x: 16
                    y: bank.offset + 32 + index * 20
                    component Action: Ink {
                        width: 194
                        height: 20
                        font.pixelSize: 14
                        display: true
                        color: text === "—" ? "#95a0a6" : text === "Unknown" ? "#ffb17b" : "#94eed8"
                        Help {
                            text: parent.truncated ? parent.text :
                                  parent.text === "Macro reference" ? "The mouse points to a macro. Its contents are not read." : ""
                        }
                    }
                    Ink {
                        objectName: "buttonName_" + entry.index
                        width: 101
                        height: 20
                        font.pixelSize: 14
                        text: slots.sheet.keyboard ? String(entry.index + 1) : slots.sheet.session.profile.mousePositions[entry.index]
                    }
                    Action {
                        objectName: "buttonMain_" + entry.index
                        text: slots.sheet.bindings[entry.index] || "—"
                    }
                    Action {
                        objectName: "buttonShift_" + entry.index
                        text: slots.sheet.shifted[entry.index] || "—"
                    }
                }
            }
        }
    }
    readonly property bool ready: sheet.received && !sheet.failure
    function field(key) { return ready ? sheet.output[sheet.unit + "/slot" + key] : undefined; }

    Row {
        visible: !slots.table
        width: parent.width
        spacing: 6
        Repeater {
            model: 5
            Cap {
                required property int index
                objectName: "readSlot_" + (index + 1)
                width: (slots.width - 24) / 5
                height: 40
                text: "Slot " + (index + 1)
                enabled: slots.sheet.canRead && !slots.sheet.failure && !!slots.sheet.slotStates[index]
                latched: slots.sheet.viewSlot === index + 1
                hint: enabled ? "Inspect slot " + (index + 1) + " without switching the mouse to it." : slots.sheet.failure ? "Refresh to read the mouse again." : "No slot was reported here."
                onClicked: if (!latched) slots.sheet.inspect(index + 1)
            }
        }
    }
    Well {
        visible: !slots.table
        width: parent.width
        y: 48
        height: parent.height - y
        base: "#152026"
        Ink {
            objectName: "slotName"
            x: 18
            y: 8
            width: parent.width - 158
            height: 33
            font.pixelSize: 17
            text: slots.ready ? slots.field("Name") || "Unnamed profile" : "Slot " + slots.sheet.viewSlot
            Help { text: parent.truncated ? parent.text : "" }
        }
        Ink {
            objectName: "slotState"
            anchors.right: parent.right
            anchors.rightMargin: 18
            y: 8
            height: 33
            display: true
            text: !slots.ready ? "" : slots.sheet.viewSlot === slots.sheet.slot ? "Active" :
                  slots.sheet.slotStates[slots.sheet.viewSlot - 1] === "enabled" ? "Enabled" : "Disabled"
            color: text === "Active" ? "#94eed8" : "#c2c8ca"
        }
        Ink {
            x: 18
            y: 43
            height: 27
            stamp: true
            text: "Stages"
        }
        Ink {
            objectName: "slotStages"
            x: 107
            y: 43
            height: 27
            width: parent.width - x - 18
            display: true
            font.pixelSize: 15
            text: slots.sheet.levels.join(" · ") || "—"
        }
        Rectangle { x: 18; y: 81; width: parent.width - 36; height: 1; color: "#405056" }
        Grid {
            x: 18
            y: 92
            width: parent.width - x - 4
            columns: 3
            rowSpacing: 5
            Repeater {
                model: ["Default", "Shift", "Report rate", "Primary", "Main layer", "G-Shift"]
                Item {
                    id: cell
                    required property int index
                    required property string modelData
                    width: (slots.width - 22) / 3
                    height: 49
                    Ink { height: 20; text: cell.modelData; stamp: true }
                    Ink {
                        objectName: "slotValue_" + cell.index
                        y: 20
                        height: 29
                        display: true
                        font.pixelSize: 16
                        text: {
                            if (!slots.ready)
                                return "—";
                            switch (cell.index) {
                            case 0: return slots.sheet.normal ? slots.sheet.normal + " DPI" : "—";
                            case 1: return slots.sheet.shift ? slots.sheet.shift + " DPI" : "—";
                            case 2: return slots.field("Rate") + " Hz";
                            case 3: return slots.field("Primary") === 1 ? "Left" : slots.field("Primary") === 2 ? "Right" : "—";
                            default: {
                                // G-Shift has no alternate binding for the selector itself.
                                const bank = cell.index === 4 ? slots.sheet.bindings : slots.sheet.shifted;
                                const count = Array.from(bank).filter(value => value).length;
                                return count ? count + (count === 1 ? " entry" : " entries") : "—";
                            }
                            }
                        }
                    }
                    Help {
                        text: ["Starting speed stored in this slot.", "Speed while DPI Shift is held.",
                               "Report rate stored in the mouse profile.", "The primary mouse button.",
                               "Stored main button entries, including unassigned controls.",
                               "Stored G-Shift entries. Open Buttons to compare the layers."][cell.index]
                    }
                }
            }
        }
    }
}

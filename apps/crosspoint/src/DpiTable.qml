pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

FloatingPanel {
    id: panel
    required property Session session
    property var speeds: []
    property int normal: -1
    property int shift: -1
    readonly property var numbers: speeds.map(Number)
    readonly property bool valid: normal >= 0 && shift >= 0 && normal < numbers.length && shift < numbers.length && numbers.length <= 5 && numbers.every((n, i) => !problem(i))
    readonly property var draft: ({
        levels: numbers.slice().sort((a, b) => a - b),
        defaultDpi: numbers[normal],
        shiftDpi: numbers[shift]
    })
    readonly property string owner: session.lockOwner("dpi") || session.profile.title
    property string draftOwner: ""
    property var original: null
    readonly property bool stale: original !== null && (draftOwner !== owner || !session.equal(original, session.edits.dpi))
    readonly property bool changed: !session.equal(session.edits.dpi, draft)
    readonly property string correction: stale ? "Profile speeds changed. Discard edits to reload them."
        : !valid ? problem(numbers.findIndex((n, i) => !!problem(i))) : ""
    readonly property string applyBlock: correction || (!session.saved ? "Reload the profile to save changes."
        : !changed ? "These stages already match the profile." : "")
    function problem(i) {
        const n = numbers[i];
        if (!Number.isInteger(n) || n < 100 || n > 25600 || n % 50)
            return "Use 100 to 25,600 in steps of 50.";
        return numbers.indexOf(n) === numbers.lastIndexOf(n) ? "" : "Each speed must be unique.";
    }
    property int sourceSlot: 0
    function openSlot(number, table) {
        open();
        load(table, number);
    }
    function reset() { load(session.edits.dpi, 0); }
    function load(table, number) {
        draftOwner = owner;
        original = session.edits.dpi;
        sourceSlot = number;
        normal = table.levels.indexOf(table.defaultDpi);
        shift = table.levels.indexOf(table.shiftDpi);
        speeds = table.levels.map(n => String(n));
    }
    function add() {
        let value = Math.max(...numbers) + 50;
        if (value > 25600)
            value = 100;
        while (numbers.includes(value))
            value += 50;
        speeds = speeds.concat(String(value));
        rows.itemAt(speeds.length - 1).edit();
    }
    function remove(i) {
        if (i === shift || speeds.length < 2)
            return;
        if (i < shift)
            shift--;
        if (i < normal || (i === normal && normal > 0))
            normal--;
        speeds = speeds.filter((s, j) => j !== i);
    }
    onAboutToShow: reset()
    Connections {
        target: panel.session
        function onSelectedUidChanged() { panel.close(); }
        function onCurrentChanged() { panel.close(); }
    }
    width: 506
    height: 427
    contentItem: Column {
        spacing: 8
        Item {
            width: parent.width
            height: 34
            Ink {
                width: parent.width - 125
                height: parent.height
                objectName: "dpiTableTitle"
                text: (panel.sourceSlot ? "Slot " + panel.sourceSlot + " DPI" : "DPI stages") + "   /   " + panel.draftOwner
                stamp: true
            }
            Cap {
                anchors.right: parent.right
                objectName: "addDpi"
                width: 111
                height: 33
                size: 14
                text: "Add stage"
                enabled: panel.valid && panel.speeds.length < 5
                hint: !panel.valid ? panel.correction : enabled ? "Add a speed. Apply to save it."
                      : "Five stages is the limit. Remove one to add another."
                onClicked: panel.add()
            }
        }
        Well {
            width: parent.width
            height: 256
            base: "#182226"
            Column {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 6
                Repeater {
                    id: rows
                    model: 5
                    Row {
                        id: row
                        required property int index
                        visible: index < panel.speeds.length
                        spacing: 7
                        function edit() {
                            field.forceActiveFocus();
                            field.selectAll();
                        }
                        C.TextField {
                            id: field
                            objectName: "dpiInput_" + row.index
                            Accessible.name: marker.stage ? "DPI stage " + marker.stage + " · " + marker.description : "DPI row " + (row.index + 1)
                            width: 110
                            height: 42
                            selectByMouse: true
                            font.family: "Hack"
                            font.pixelSize: 17
                            horizontalAlignment: TextInput.AlignHCenter
                            maximumLength: 5
                            validator: RegularExpressionValidator { regularExpression: /[0-9]{0,5}/ }
                            color: panel.problem(row.index) ? "#ff9e70" : "#99ead9"
                            text: panel.speeds[row.index] ?? ""
                            background: Well { base: "#102124"; radius: 5 }
                            DpiIndicator {
                                id: marker
                                objectName: "tableIndicator_" + row.index
                                x: 9
                                anchors.verticalCenter: parent.verticalCenter
                                stage: panel.valid && row.visible ? panel.draft.levels.indexOf(panel.numbers[row.index]) + 1 : 0
                            }
                            Help { text: panel.problem(row.index) || (marker.stage ? "Stage " + marker.stage + " · " + marker.description + " after sorting. " : "") + "Enter a speed in steps of 50 DPI." }
                            onTextEdited: {
                                const values = panel.speeds.slice();
                                values[row.index] = text;
                                panel.speeds = values;
                            }
                            onAccepted: if (row.index + 1 < panel.speeds.length) rows.itemAt(row.index + 1).edit()
                        }
                        Cap {
                            objectName: "dpiDefault_" + row.index
                            width: 108
                            height: 42
                            latched: panel.normal === row.index
                            text: "Default"
                            hint: "Start this profile at this speed."
                            onClicked: panel.normal = row.index
                        }
                        Cap {
                            objectName: "dpiShift_" + row.index
                            width: 108
                            height: 42
                            latched: panel.shift === row.index
                            text: "Shift"
                            hint: "Use this speed while holding DPI Shift."
                            onClicked: panel.shift = row.index
                        }
                        Cap {
                            objectName: "dpiRemove_" + row.index
                            width: 109
                            height: 42
                            enabled: panel.shift !== row.index && panel.speeds.length > 1
                            text: "Remove"
                            hint: enabled ? "Remove this speed. Apply to save the new table."
                                : panel.speeds.length < 2 ? "Keep at least one stage." : "Assign Shift to another stage first."
                            onClicked: panel.remove(row.index)
                        }
                    }
                }
            }
        }
        Ink {
            height: 35
            width: parent.width
            font.pixelSize: 14
            wrapMode: Text.WordWrap
            color: panel.valid && !panel.stale ? "#c7d3d7" : "#ffb48a"
            text: panel.correction || (panel.sourceSlot ? "Apply sorts these speeds and saves them to the profile above."
                : "100 – 25,600 DPI in steps of 50. Apply sorts the stages by speed.")
        }
        Row {
            spacing: 9
            Cap {
                objectName: "resetTable"
                width: 169
                text: "Discard edits"
                enabled: !!panel.correction || panel.changed
                hint: enabled ? "Reload the stages from " + panel.owner + "." : "There are no changes to discard."
                onClicked: panel.reset()
            }
            Cap {
                objectName: "cancelDpi"
                width: 139
                text: "Cancel"
                onClicked: panel.close()
            }
            Cap {
                objectName: "applyDpi"
                width: 152
                enabled: !panel.applyBlock
                ivory: enabled
                text: "Apply"
                hint: panel.applyBlock || "Save these stages to " + panel.draftOwner + ". Undo with Ctrl+Z."
                onClicked: {
                    panel.session.change("dpi", panel.draft);
                    panel.close();
                }
            }
        }
    }
}

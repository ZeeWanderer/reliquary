pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: writer
    signal save(string value, bool existing)
    signal remove()
    signal cancel()
    property bool existing: false
    property string initial: ""
    property bool picking: false
    readonly property bool dirty: input.text !== initial
    readonly property int limit: 4096
    readonly property string guidance: "Saved as plain text. Avoid passwords. Line breaks send Enter. To play, choose Allow text in Assignments."
    readonly property string problem: {
        const value = input.text;
        if (value.length > limit)
            return "Shorten the text to 4096 units. Most emoji use two or more.";
        if (/[\0\r]/.test(value))
            return "Remove null characters and carriage returns. Use Enter for a new line.";
        for (let i = 0; i < value.length; ++i) {
            const code = value.charCodeAt(i);
            if (code < 0xd800 || code > 0xdfff)
                continue;
            const next = value.charCodeAt(++i);
            if (code > 0xdbff || !(next >= 0xdc00 && next <= 0xdfff))
                return "Incomplete Unicode character. Remove or replace it before saving.";
        }
        return "";
    }

    function begin(value) {
        existing = value !== null;
        initial = value ?? "";
        input.text = initial;
        input.cursorPosition = input.length;
        focusText();
    }
    function focusText() {
        input.forceActiveFocus();
    }
    function cancelEditing() {
        if (picking) {
            picking = false;
            focusText();
        } else {
            cancel();
        }
    }
    function appendEmoji(emoji) {
        // Picker entries are appended, even if text is selected.
        input.deselect();
        input.insert(input.length, emoji);
        input.cursorPosition = input.length;
        focusText();
    }

    Ink {
        x: 4
        width: 135
        height: 36
        stamp: true
        text: writer.existing ? "Edit text" : "Insert text"
    }
    Ink {
        x: 140
        width: 108
        height: 36
        display: true
        font.pixelSize: 14
        horizontalAlignment: Text.AlignRight
        color: writer.problem ? "#ffbe87" : "#94eed8"
        text: input.text.length + " / " + writer.limit
        Help { text: "UTF-16 units in this block. Some symbols use more than one." }
    }
    Cap {
        x: 258
        width: 77
        height: 36
        objectName: "macroTextClear"
        text: "Clear"
        enabled: input.length > 0
        hint: "Empty the field. Cancel keeps the original step."
        onClicked: { input.clear(); writer.focusText(); }
    }
    Cap {
        x: 342
        width: 100
        height: 36
        objectName: "macroTextEmoji"
        text: "Emoji"
        latched: writer.picking
        hint: "Choose an emoji to append to the end of this text."
        onClicked: { writer.picking = !writer.picking; writer.focusText(); }
    }
    Well {
        y: 44
        width: parent.width
        height: parent.height - (writer.picking ? 230 : 92)
        base: "#112529"
        Flickable {
            id: viewport
            objectName: "textViewport"
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            C.TextArea.flickable: C.TextArea {
                id: input
                objectName: "macroTextInput"
                Accessible.name: "Macro text"
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                persistentSelection: true
                tabStopDistance: 38
                background: null
                padding: 6
                rightPadding: rail.gutter + 6
                color: "#c3f8e9"
                placeholderTextColor: "#90bcb4"
                placeholderText: "Type or paste plain text"
                selectionColor: "#336f66"
                selectedTextColor: "#ffffff"
                font.family: "Hack"
                font.pixelSize: 16
                Keys.onShortcutOverride: event => event.accepted = event.key !== Qt.Key_Escape
                Keys.onPressed: event => {
                    if (event.key !== Qt.Key_Tab || event.modifiers)
                        return;
                    event.accepted = true;
                    const at = input.selectionStart;
                    if (at !== input.selectionEnd)
                        input.remove(at, input.selectionEnd);
                    input.insert(at, "\t");
                    input.cursorPosition = at + 1;
                }
            }
        }
        ListScroll { id: rail; view: viewport }
    }

    Loader {
        y: parent.height - 178
        width: parent.width
        height: 130
        active: writer.picking
        sourceComponent: Item {
            id: picker
            property int category: 0
            readonly property var choices: [
                ["🙂","😀","😄","😅","😂","🤣","😊","😍","🥰","😎","😉","🤔","😮","🥳","😭","😢","😬","😡","🙃","😴"],
                ["👋","👍","👎","👏","🙌","🤝","🙏","👌","🤞","🤟","✌️","🤘","💪","✋","👊","🫶","👈","👉","👆","👇"],
                ["❤️","🧡","💛","💚","💙","💜","🖤","🤍","🤎","🩷","💖","💕","💞","💘","💔","❤️‍🔥","❤️‍🩹","💓","💗","💝"],
                ["🎮","🕹️","🏆","🥇","🎯","🚀","🔔","💡","🔑","🎵","🎧","🎉","🎁","🍕","☕","🐈","🐕","🦊","🌈","🌙"],
                ["✅","❌","⚠️","⛔","❓","❗","💯","💥","🔥","✨","⭐","⚡","💤","♻️","⏰","🔄","⬅️","➡️","⬆️","⬇️"]
            ]
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 5
                Repeater {
                    model: ["Faces", "Hands", "Hearts", "Objects", "Symbols"]
                    Cap {
                        required property int index
                        required property string modelData
                        objectName: "macroEmojiGroup_" + index
                        width: 84
                        height: 34
                        text: modelData
                        latched: picker.category === index
                        onClicked: { picker.category = index; writer.focusText(); }
                    }
                }
            }
            Grid {
                y: 40
                anchors.horizontalCenter: parent.horizontalCenter
                columns: 10
                spacing: 5
                Repeater {
                    model: picker.choices[picker.category]
                    Cap {
                        required property int index
                        required property string modelData
                        objectName: "macroEmoji_" + index
                        width: 39
                        height: 42
                        text: modelData
                        size: 20
                        enabled: input.text.length + modelData.length <= writer.limit
                        hint: enabled ? "Append " + text : "Make room for this emoji first."
                        onClicked: writer.appendEmoji(modelData)
                    }
                }
            }
        }
    }
    Cap {
        y: parent.height - 38
        width: 124
        height: 38
        objectName: "macroTextRemove"
        visible: writer.existing
        text: "Remove step"
        hint: "Delete this text step from the macro."
        onClicked: writer.remove()
    }
    Cap {
        x: parent.width - 246
        y: parent.height - 38
        width: 118
        height: 38
        objectName: "macroTextCancel"
        text: "Cancel"
        hint: "Discard edits to this block."
        onClicked: writer.cancel()
    }
    Cap {
        x: parent.width - 120
        y: parent.height - 38
        width: 120
        height: 38
        objectName: "macroTextDone"
        text: "Done"
        ivory: enabled
        enabled: input.length > 0 && !writer.problem && !input.inputMethodComposing
        hint: !input.length ? "Enter text to keep this step." : writer.problem || "Keep this block in the macro draft."
        onClicked: writer.save(input.text, writer.existing)
    }
}

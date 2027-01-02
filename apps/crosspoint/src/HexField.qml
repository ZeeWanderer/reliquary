import QtQuick
import QtQuick.Controls.Basic as C

C.TextField {
    id: field
    required property string value
    property bool preview: false
    signal entered(string hex)
    text: value.toUpperCase()
    Accessible.name: "Hex color"
    selectByMouse: true
    validator: RegularExpressionValidator { regularExpression: /#?(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6})/ }
    font.family: "Hack"
    font.pixelSize: preview ? 16 : 13
    color: !acceptableInput && text ? "#ffb789" : preview ? "#94eed8" : "#e4eded"
    padding: preview ? 4 : 3
    horizontalAlignment: TextInput.AlignHCenter
    background: Rectangle {
        color: "#1c2328"
        border.color: field.activeFocus ? "#ffc079" : "#505b61"
        radius: 4
    }
    Help {
        text: (field.value ? "" : "The selected keys have different colors. ")
            + "Enter three or six hex digits, with or without #."
            + (field.preview ? "" : " Press Enter to paint.")
    }
    function normalized() {
        const digits = text.replace(/^#/, "").toLowerCase();
        return "#" + (digits.length === 3 ? digits.replace(/./g, "$&$&") : digits);
    }
    function submit() {
        const hex = normalized();
        if (hex !== value || !preview)
            entered(hex);
    }
    function restore() {
        text = Qt.binding(() => value.toUpperCase());
    }
    onAccepted: {
        submit();
        restore();
        if (!preview) focus = false;
    }
    onActiveFocusChanged: {
        if (activeFocus) {
            selectAll();
        } else {
            if (preview && acceptableInput) submit();
            restore();
        }
    }
    Keys.onEscapePressed: event => {
        if (preview) event.accepted = false;
        else focus = false;
    }
}

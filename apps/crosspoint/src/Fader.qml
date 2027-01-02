pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

C.Slider {
    id: slide
    from: 0
    to: 100
    stepSize: 1
    implicitHeight: 42
    leftPadding: 9
    rightPadding: 9
    property color accent: "#ff9b55"
    property Item valueLabel
    required property string destination
    required property real acceptedValue
    live: false
    value: acceptedValue
    property bool armed: false
    property int stepKey: 0
    readonly property real preview: pressed && armed ? valueAt(position) : acceptedValue
    readonly property real resting: to === from ? 0 : Math.max(0, Math.min(1, (acceptedValue - from) / (to - from)))
    readonly property real travel: pressed && armed ? visualPosition : mirrored ? 1 - resting : resting
    Help {
        companion: slide.valueLabel
        text: slide.Accessible.name + (slide.enabled ? " · Drag or use the arrow keys to adjust." : "")
            + (slide.Accessible.description ? "\n" + slide.Accessible.description : "")
    }
    signal commit(real level)
    // Keep the entire gesture tied to the same field. A round trip to
    // another profile also ends it, even when both values are equal.
    onDestinationChanged: armed = false
    onAcceptedValueChanged: armed = false
    onVisibleChanged: if (!visible) armed = false
    onEnabledChanged: if (!enabled) armed = false
    onActiveFocusChanged: if (!activeFocus) {
        armed = false;
        // The matching release will go to the new focus item.
        if (stepKey) pressed = false;
    }
    function finish(valid) {
        armed = false;
        if (valid && visible && enabled && value !== acceptedValue)
            commit(value);
        if (value !== acceptedValue)
            value = Qt.binding(() => slide.acceptedValue);
    }
    onPressedChanged: {
        if (pressed) armed = visible && enabled;
        else {
            stepKey = 0;
            finish(armed);
        }
    }
    onMoved: if (!pressed) finish(true)
    Keys.onShortcutOverride: event => {
        if (pressed && event.key === Qt.Key_Escape) event.accepted = true;
    }
    Keys.onPressed: event => {
        if (pressed) {
            if (event.key === Qt.Key_Escape) {
                armed = false;
                event.accepted = true;
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                event.accepted = event.key !== stepKey;
            }
        } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
            stepKey = event.key;
        }
    }
    // Qt ends a slider press on any key release. Only the arrow that
    // started a keyboard adjustment can release it. A drag owns its release.
    Keys.onReleased: event => {
        if (pressed && event.key !== stepKey) event.accepted = true;
        else if (!pressed) stepKey = 0;
    }
    background: Item {
        anchors.fill: parent
        Repeater {
            model: 21
            Rectangle {
                required property int index
                width: 1
                height: index % 5 === 0 ? 26 : 16
                x: Math.round(19 + (slide.width - 38) * index / 20)
                y: (slide.height - height) / 2
                color: index % 5 === 0 ? "#b2b7b6" : "#6c7478"
            }
        }
        Rectangle {
            x: 9
            y: parent.height / 2 - 3
            width: parent.width - 18
            height: 7
            radius: 3
            color: "#090e12"
            border.color: "#11181c"
            Rectangle {
                width: parent.width - 2
                x: 1
                height: 1
                y: parent.height
                color: "#6a7278"
            }
            Rectangle {
                width: Math.max(0, slide.travel * (parent.width - 20) + 7)
                x: 3
                height: 2
                y: 2
                radius: 1
                color: slide.enabled ? slide.accent : "#768088"
            }
        }
    }
    handle: Rectangle {
        width: 22
        height: 35
        radius: 4
        x: slide.leftPadding + slide.travel * (slide.availableWidth - width)
        y: (slide.height - height) / 2
        border.color: slide.visualFocus ? "#8bfce2" : "#101318"
        gradient: Gradient {
            GradientStop {
                position: 0
                color: slide.enabled ? "#fff9eb" : "#a1aab1"
            }
            GradientStop {
                position: .14
                color: slide.enabled ? "#d2ccbd" : "#737e85"
            }
            GradientStop {
                position: .48
                color: slide.enabled ? "#afa99b" : "#525e66"
            }
            GradientStop {
                position: .52
                color: slide.enabled ? "#fdf6df" : "#8c979f"
            }
            GradientStop {
                position: .9
                color: slide.enabled ? "#dcd5c1" : "#677179"
            }
            GradientStop {
                position: 1
                color: slide.enabled ? "#7e786d" : "#3c474e"
            }
        }
        Rectangle {
            x: 2
            width: parent.width - 4
            height: 3
            anchors.verticalCenter: parent.verticalCenter
            color: "#353331"
        }
    }
    HoverHandler {
        cursorShape: slide.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
}

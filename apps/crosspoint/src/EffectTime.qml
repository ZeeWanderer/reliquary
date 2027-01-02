pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

// The same speed direction applies to background cycles and press effects.
// A timing field stays in milliseconds through preview, storage and output.
Column {
    id: row
    required property Session session
    required property string field
    required property string label
    property bool reaction: false
    property bool inactive: false
    signal applied()
    readonly property var limits: session.host.effectTiming(field)
    readonly property int duration: session.edits[field] ?? limits.maximum ?? 0
    spacing: 6

    Item {
        width: parent.width
        height: 27
        Ink {
            id: title
            stamp: true
            height: parent.height
            text: row.label
        }
        Ink {
            id: readout
            objectName: speed.objectName + "Value"
            anchors.left: title.right
            anchors.leftMargin: 9
            anchors.right: source.left
            anchors.rightMargin: 4
            height: parent.height
            display: true
            font.pixelSize: 14
            readonly property int ms: Math.round(speed.preview)
            text: row.inactive ? "—" : row.limits.step === 1 || ms % 100 ? ms + " ms" : (ms / 1000).toFixed(1) + " s"
            Help { text: readout.truncated ? readout.text : "" }
        }
        SettingSource {
            id: source
            anchors.right: parent.right
            session: row.session
            setting: row.field
            visible: !row.inactive
        }
    }
    Fader {
        id: speed
        valueLabel: readout
        objectName: row.reaction ? "typingDuration" : row.field
        width: parent.width
        height: 35
        enabled: !row.inactive && row.limits.step !== undefined
        opacity: enabled ? 1 : 0.45
        from: row.limits.maximum ?? 0
        to: row.limits.minimum ?? 0
        stepSize: row.limits.step ?? 1
        snapMode: C.Slider.SnapAlways
        destination: row.session.settingDestination(row.field) + "/" + row.session.pattern
        acceptedValue: row.inactive ? from : row.duration
        Accessible.name: row.session.title(row.field) + " in milliseconds. Move right for a faster effect"

        // Qt 6.12 increments the numeric value on Right even for a reversed
        // range. Keyboard movement should agree with dragging the thumb.
        Keys.onPressed: event => {
            if (pressed || event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return;
            let next;
            switch (event.key) {
            case Qt.Key_Home: next = from; break;
            case Qt.Key_End: next = to; break;
            case Qt.Key_Left:
            case Qt.Key_Down: next = value + stepSize; break;
            case Qt.Key_Right:
            case Qt.Key_Up: next = value - stepSize; break;
            default: return;
            }
            event.accepted = true;
            commit(Math.max(to, Math.min(from, next)));
        }

        onCommit: level => {
            if (level !== row.duration && row.session.change(row.field, level))
                row.applied();
        }
    }
}

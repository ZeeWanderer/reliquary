pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

C.AbstractButton {
    id: cap
    property string hint: Accessible.name || text
    property bool showHint: true
    property string helpText: hint
    property alias hintCompanion: help.companion
    Help { id: help; text: cap.showHint ? cap.helpText : "" }
    property bool latched: false
    property bool ivory: latched
    property bool orange: false
    readonly property bool orangeFace: orange && enabled
    property color ink: ivory || orangeFace ? "#1c2124" : enabled ? "#eeeade" : "#879097"
    property int depth: height < 32 ? 2 : 3
    property color plastic: orangeFace ? "#fc8d46" : ivory ? "#ede5cf" : "#464e56"
    readonly property int travel: mount.travel
    property int size: 14
    property string symbol: ""
    // A visible keyboard focus ring owns Space. Pointer edits can still
    // leave Space available for the animation editor's playback shortcut.
    Keys.onShortcutOverride: event => {
        if (visualFocus && event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier)
            event.accepted = true;
    }
    function restoreFocus() {
        // Popup can give the opener focus before its closed handler runs.
        // Asking an already focused key again leaves Qt.OtherFocusReason.
        forceActiveFocus(Qt.BacktabFocusReason);
        if (activeFocus && !visualFocus)
            focusReason = Qt.BacktabFocusReason;
    }
    implicitWidth: 108
    implicitHeight: 44
    padding: 3
    topPadding: padding + travel
    bottomPadding: padding + depth - travel
    hoverEnabled: true
    background: KeyMount {
        id: mount
        control: cap
        depth: cap.depth
        latched: cap.latched
        wall: Qt.darker(cap.plastic, 1.92)
        Rectangle {
            anchors.fill: parent
            radius: mount.corners
            gradient: Gradient {
                GradientStop { position: 0; color: mount.projection < 0 ? Qt.darker(cap.plastic, 1.65) : Qt.lighter(cap.plastic, 1.36) }
                GradientStop { position: .09; color: Qt.lighter(cap.plastic, cap.hovered && !cap.down ? 1.23 : 1.09) }
                GradientStop { position: .81; color: cap.plastic }
                GradientStop { position: 1; color: Qt.darker(cap.plastic, 1.16) }
            }
            border.color: cap.latched ? "#39000000" : "#25ffffff"
        }
    }
    contentItem: Ink {
        horizontalAlignment: Text.AlignHCenter
        text: cap.symbol || cap.text
        font.family: cap.symbol ? "DejaVu Sans" : "Lato"
        font.pixelSize: cap.size
        color: cap.ink
        font.weight: Font.Black
    }
    HoverHandler {
        cursorShape: cap.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
}

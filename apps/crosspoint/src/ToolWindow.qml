pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Reliquary.Desktop

ApplicationWindow {
    id: tool
    required property Window editor
    required property string role
    required property string caption
    required property size opening
    property bool choosing: false
    property bool initialized: false
    property Item helpScope: null
    readonly property alias hints: tip
    readonly property alias workArea: area
    title: "Crosspoint — " + caption
    background: null
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    // A tool is independent until it owes a result to an open draft.
    transientParent: choosing ? editor : null
    modality: choosing ? Qt.WindowModal : Qt.NonModal
    font: editor.font
    HelpTip { id: tip; frame: tool; scope: tool.helpScope }
    WindowPlacement { id: placement }
    function present(asChooser) {
        if (visible && choosing !== asChooser)
            hide();
        choosing = asChooser;
        if (!initialized) {
            initialized = true;
            const bounds = WindowFit.available(editor.screen);
            placement.open(tool, role, Qt.size(Math.max(minimumWidth, Math.min(opening.width, bounds.width - 44)),
                                              Math.max(minimumHeight, Math.min(opening.height, bounds.height - 46))));
        } else if (!visible || visibility === Window.Minimized) {
            if (placement.fullscreen) showFullScreen();
            else if (placement.maximized) showMaximized();
            else showNormal();
        }
        raise();
        requestActivate();
    }
    Shortcut { sequences: [StandardKey.Close]; onActivated: tool.close() }
    Shortcut { sequence: "F11"; onActivated: placement.toggleFullscreen() }
    Shell {
        anchors.fill: parent
        radius: placement.framed ? 17 : 0
    }
    Item {
        anchors.fill: parent
        TitleDrag {
            width: parent.width
            height: 66
            onDoubleClicked: placement.toggleMaximized()
        }
        Emblem { x: 46; y: 16; scale: .8 }
        Ink {
            x: 95
            height: 65
            width: parent.width - 270
            text: tool.caption.toUpperCase()
            font.italic: true
            font.weight: Font.Black
            font.pixelSize: 22
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 47
            y: 14
            spacing: 4
            WindowKeys {
                onMinimize: placement.minimize()
                onMaximize: placement.toggleMaximized()
            }
        }
        Trim { x: 4; y: 64; width: parent.width - 8 }
        Item {
            id: area
            x: 26
            y: 82
            width: parent.width - 52
            height: parent.height - 105
        }
    }
    WindowEdges { target: tool; framed: placement.framed }
}

pragma ComponentBehavior: Bound
import QtQuick

// Each window owns just one tooltip, shared by all keyboard targets.
Item {
    id: help
    required property string text
    property Item companion
    anchors.fill: parent
    readonly property var presenter: Window.window?.hints ?? null
    readonly property bool requested: visible && !!text && (pointer.hovered || (parent?.visualFocus ?? false)) && !(parent?.down ?? false) && !(parent?.pressed ?? false) && !!presenter && presenter.accepts(help)
    onRequestedChanged: {
        if (!presenter)
            return;
        if (requested)
            presenter.offer(help);
        else if (presenter.owner === help)
            presenter.owner = null;
    }
    HoverHandler { id: pointer; blocking: false }
}

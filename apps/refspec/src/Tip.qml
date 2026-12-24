import QtQuick

Item {
    id: request
    required property bool shown
    required property string text
    property string detail: ""
    readonly property var host: Window.window?.hints
    readonly property bool active: shown && visible && !!text && !!host && !Window.window.menuVisible
    onActiveChanged: {
        if (active) host.offer(request)
        else if (host?.owner===request) host.owner=null
    }
}

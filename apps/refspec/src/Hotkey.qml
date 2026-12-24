import QtQuick
import "Commands.js" as Commands

// The same Shortcut that handles the key advertises it to its window.
Shortcut {
    id: binding
    required property var host
    property string command: ""
    property string label: Commands.label(command)
    property string scope: "Application"
    sequence: Commands.key(command)
    // A transient window also keeps its parent active. Only the window
    // holding keyboard focus may register a matching sequence.
    property bool available: true
    enabled: available && !!host?.contentItem.activeFocus
    autoRepeat: false
    property var registered
    function registerWith(window) {
        if (registered) {
            const index=registered.hotkeys.indexOf(binding)
            if (index>=0) registered.hotkeys.splice(index,1)
        }
        registered=window
        if (window) window.hotkeys.push(binding)
    }
    onHostChanged: registerWith(host)
    Component.onDestruction: registerWith(null)
}

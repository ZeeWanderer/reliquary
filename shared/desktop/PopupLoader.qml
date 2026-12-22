pragma ComponentBehavior: Bound
import QtQuick

// Defer construction until the first command. Reuse the same popup so
// bindings, focus handling and any in-flight operations survive closing.
Loader {
    active: false
    readonly property bool showing: item?.visible ?? false
    function get(): QtObject {
        active = true
        return item
    }
}

import QtQuick

// Sample elapsed time again when a hidden preview returns. The renderer
// supplies the next deadline, including long holds and short final ticks.
Timer {
    id: clock
    required property bool active
    required property var sample
    property bool ready: false
    function resample() {
        stop();
        if (!ready || !active)
            return;
        const delay = sample();
        if (delay > 0) {
            interval = delay;
            start();
        }
    }
    Component.onCompleted: { ready = true; resample(); }
    onActiveChanged: resample()
    onTriggered: resample()
}

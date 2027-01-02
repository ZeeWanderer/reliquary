pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: report
    objectName: "diagnosticReport"
    required property var host
    property var current: []
    property var history: []
    property double start: 0
    property string result
    property string feedback
    readonly property bool recording: limit.running
    readonly property bool frozen: !!result
    readonly property var lines: history.length ? history : current

    function observe() {
        if (frozen || !visible)
            return;
        const snapshot = host.diagnosticSnapshot();
        const next = Array.from(snapshot.lines);
        if (recording) {
            const elapsed = snapshot.tick - start;
            if (elapsed >= limit.interval) {
                stop("Time limit reached");
                return;
            }
            const updates = next.filter(line => !current.includes(line));
            if (next.length < current.length)
                updates.unshift("Device list shortened");
            if (updates.length) {
                const prefix = (elapsed / 1000).toFixed(3) + " s    ";
                const follow = rows.atYEnd;
                const offset = rows.contentY - rows.originY;
                history = history.concat(updates.map(line => prefix + line)).slice(0, 120);
                rows.forceLayout();
                if (follow)
                    rows.positionViewAtEnd();
                else
                    rows.contentY = rows.originY + offset;
                if (history.length === 120)
                    stop("Report full");
            }
        }
        if (!recording && feedback && (current.length !== next.length || next.some((line, i) => line !== current[i])))
            feedback = "";
        current = next;
    }
    function begin() {
        feedback = "";
        const initial = host.diagnosticSnapshot();
        start = initial.tick;
        current = Array.from(initial.lines);
        history = ["Initial state", ...current, "Changes"].slice(0, 120);
        if (history.length === 120)
            result = "Report full";
        else
            limit.start();
        rows.forceLayout();
        rows.positionViewAtEnd();
    }
    function stop(reason) {
        limit.stop();
        result = reason === "Stopped" && history[history.length - 1] === "Changes" ? "No changes recorded" : reason;
    }
    function clear() {
        feedback = "";
        result = "";
        history = [];
        observe();
        bar.resetPosition();
    }
    Component.onCompleted: observe()
    onVisibleChanged: {
        if (!visible && recording)
            stop("Stopped on leaving Diagnostics");
        if (visible)
            observe();
    }
    Timer {
        id: limit
        objectName: "recordingLimit"
        interval: 60000
        onTriggered: report.stop("Time limit reached")
    }
    Connections {
        target: report.host
        enabled: report.visible && !report.frozen
        function onOutputChanged() { report.observe(); }
        function onDevicesChanged() { report.observe(); }
        function onPreferencesChanged() { report.observe(); }
        function onRoutingChanged() { report.observe(); }
        function onTrayChanged() { report.observe(); }
    }
    Well {
        width: parent.width
        height: 215
        ListScroll { id: bar; view: rows }
        ListView {
            id: rows
            objectName: "diagnosticLines"
            anchors.fill: parent
            anchors.margins: 9
            model: report.lines
            clip: true
            interactive: false
            keyNavigationEnabled: true
            activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds
            delegate: Ink {
                required property string modelData
                width: rows.width - 12 - bar.gutter
                x: 6
                height: Math.max(28, implicitHeight + 6)
                wrapMode: Text.WordWrap
                text: modelData
                color: modelData === "Changes" || modelData === "Initial state" || modelData.startsWith("Crosspoint ") ? "#94eed8" : "#e0e6e9"
                font.pixelSize: 14
            }
        }
    }
    Row {
        y: 226
        spacing: 7
        Cap {
            objectName: "recordReport"
            width: 132
            height: 40
            ivory: enabled && !report.recording
            orange: report.recording
            latched: report.recording
            text: report.recording ? "Stop" : "Record changes"
            enabled: !report.frozen
            hint: report.frozen ? "Clear the previous report to record again." : report.recording
                ? "Freeze the report for review." : "Record up to 120 rows in memory. Leaving this tab stops recording."
            onClicked: report.recording ? report.stop("Stopped") : report.begin()
        }
        Cap {
            objectName: "copyReport"
            width: 118
            height: 40
            text: "Copy report"
            enabled: !report.recording && report.lines.length > 0
            hint: report.recording ? "Stop recording to copy the report."
                : "Copy the displayed lines to the system clipboard. Clipboard history may keep a copy."
            onClicked: report.feedback = report.host.copyReport(report.lines) ? "Copied" : "Clipboard unavailable"
        }
        Cap {
            objectName: "clearReport"
            width: 80
            height: 40
            text: "Clear"
            enabled: report.frozen
            hint: "Discard the recording and return to current device status."
            onClicked: report.clear()
        }
        Ink {
            width: 256
            height: 40
            horizontalAlignment: Text.AlignRight
            color: report.recording ? "#ffb082" : "#94eed8"
            text: report.feedback || report.result || (report.recording ? "Recording changes" : "Current status")
        }
    }
    Ink {
        y: 268
        x: 20
        width: parent.width - 40
        height: 52
        wrapMode: Text.WordWrap
        color: "#bfc9d0"
        font.pixelSize: 14
        text: "Records up to 60 seconds of state changes without names, IDs or key presses. Closing Settings clears the report."
    }
}

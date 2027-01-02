pragma ComponentBehavior: Bound
import QtQuick

// One independent editor per kind. Its preview and undo stack belong to
// the keyboard and profile that opened it, even while the desk moves on.
ToolWindow {
    id: tool
    required property Session origin
    required property string field
    required property string label
    readonly property var host: origin.host
    readonly property Session session: Session { host: tool.host }
    readonly property string owner: session.lockOwner(field) || session.profile.title
    property bool dirty: false
    property bool retired: false
    property bool leaving: false
    property string pending: ""
    property string issue: ""
    signal startDraft()
    signal beforeReview()
    signal releaseDraft()
    signal finish(string action)
    minimumWidth: 972
    minimumHeight: 640
    opening: Qt.size(1120, 710)
    role: host.demo ? "" : field
    caption: label + "   /   " + session.selectedDevice.name

    function open() {
        if (visible) {
            present(false);
            if (session.unit === origin.selectedDevice.uid && session.profile.title === origin.profile.title)
                return;
            if (dirty) {
                issue = "Finish or cancel this draft before editing another keyboard or profile.";
                return;
            }
            releaseDraft();
        }
        pending = "";
        issue = "";
        retired = false;
        session.fixedDevice = origin.selectedDevice;
        session.unit = origin.selectedDevice.uid;
        session.reloadProfile(origin.current);
        startDraft();
        present(false);
    }
    Connections {
        target: tool.host
        function onTitlesChanged() {
            if (tool.visible && (!tool.host.titles.includes(tool.session.profile.title)
                    || !tool.host.titles.includes(tool.owner)))
                tool.retired = true;
        }
    }
    function applyField(value) {
        const profile = session.profile;
        const id = session.unit + "/" + field;
        const index = host.titles.indexOf(profile.title);
        if (retired || index < 0 || !host.devices.some(device => device.uid === session.unit)) {
            issue = "The original keyboard or profile is unavailable. Check the device and profile.";
            return false;
        }
        // Resolve the lock again and compare only this field. Edits to
        // brightness, other keys or other devices must survive Apply.
        const latest = host.load(index);
        const lock = index < host.desktop ? "" : latest.locks[session.unit + "/" + host.panelFor(field)] ?? "";
        if (!latest.valid || lock !== session.lockOwner(field)
            || (field === "pattern" && latest.effective[session.unit + "/syncLighting"] !== profile.effective[session.unit + "/syncLighting"])
            || !session.equal(latest.effective[id], profile.effective[id])
            || !session.equal(latest.base[id], profile.base[id])) {
            issue = "This setting or its lock changed. Reopen the editor to use the current settings.";
            return false;
        }
        const before = id in latest.effective ? { [id]: latest.effective[id] } : {};
        const after = session.equal(value, session.inherited(field)) ? {} : { [id]: value };
        if (session.equal(before[id], after[id])) return true;
        const record = host.storeEdit(index, before, after, false);
        if (record.owner === undefined) {
            issue = host.error || "The profile could not be saved. Try again.";
            return false;
        }
        origin.rememberEdit(record, null, true, index);
        if (field === "pattern")
            host.requestProfileOutput(index, session.unit, "lighting");
        return true;
    }
    function ask(action) {
        beforeReview();
        if (dirty) {
            pending = action;
            present(false);
        } else leave(action);
    }
    function leave(action) {
        leaving = true;
        close();
        leaving = false;
        if (action === "quit" || action === "close")
            Qt.callLater(() => finish(action));
    }
    onClosing: event => {
        if (leaving) return;
        beforeReview();
        if (dirty) {
            event.accepted = false;
            if (!pending) pending = "cancel";
        }
    }
    onVisibleChanged: {
        if (!visible && initialized) {
            pending = "";
            releaseDraft();
        }
    }
}

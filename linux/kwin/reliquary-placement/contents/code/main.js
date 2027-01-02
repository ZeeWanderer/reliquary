const roles = ["library", "library-reader", "tracker", "multitap", "refspec", "crosspoint"];
const path = "/org/reliquary/Placement";
const iface = "org.reliquary.Placement";
const normal = 0;
const maximized = 3; // Both horizontal and vertical axes.

function snapshot(w) {
    const f = w.frameGeometry;
    const o = w.output;
    const g = o.geometry;
    return JSON.stringify({
        output: o.name, scale: o.devicePixelRatio, width: g.width, height: g.height,
        x: f.x - g.x, y: f.y - g.y
    });
}

function target(w, saved) {
    const o = w.output;
    const g = o.geometry;
    if (!saved || saved.output !== o.name || saved.scale !== o.devicePixelRatio ||
        saved.width !== g.width || saved.height !== g.height ||
        ![saved.x, saved.y, saved.w, saved.h].every(Number.isFinite) ||
        saved.w <= 0 || saved.h <= 0 || saved.w > g.width || saved.h > g.height)
        return null;

    const area = workspace.clientArea(KWin.MaximizeArea, w);
    const x = g.x + saved.x;
    const y = g.y + saved.y;
    // Keep the title bar reachable if a panel moved since the last launch.
    return {
        x: Math.max(area.x, Math.min(x, area.x + area.width - saved.w)),
        y: Math.max(area.y, Math.min(y, area.y + area.height - saved.h)),
        width: saved.w, height: saved.h
    };
}

function track(w) {
    if (!w.normalWindow || w.transient || w.pid <= 0 || !roles.includes(w.resourceClass) ||
        !w.maximizedAboutToChange || !w.frameGeometryAboutToChange)
        return;

    const service = iface + ".p" + w.pid;
    let reopening = w.maximizeMode === maximized || w.fullScreen;
    let saved = null;
    let pending = null;
    if (reopening) {
        callDBus(service, path, iface, "Restore", function(text, width, height) {
            if (!reopening || !text) return;
            try {
                saved = JSON.parse(text);
                saved.w = width;
                saved.h = height;
            } catch (_) {
                saved = null;
            }
        });
    }

    w.maximizedAboutToChange.connect(function(next) {
        pending = null;
        if (w.fullScreen || !w.output) return;
        if (next === maximized && w.maximizeMode === normal) {
            reopening = false;
            callDBus(service, path, iface, "Remember", w.tile ? "" : snapshot(w));
        } else if (next === normal && reopening) {
            reopening = false;
            if (!w.tile && !w.move && !w.resize) pending = target(w, saved);
        }
    });
    w.maximizedChanged.connect(function() { pending = null; });
    w.frameGeometryAboutToChange.connect(function() {
        if (!pending) return;
        // Consume before assigning. The setter can emit this signal again.
        const frame = pending;
        pending = null;
        w.frameGeometry = frame;
    });
}

workspace.windowAdded.connect(track);
workspace.windowList().forEach(track);

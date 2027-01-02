pragma ComponentBehavior: Bound
import QtQuick

QtObject {
    id: item
    required property Session session
    required property int profileIndex
    readonly property string title: profileIndex < 0 ? "" : session.host.titles[profileIndex] ?? ""
    readonly property bool editing: title !== "" && profileIndex === session.current && title === session.profile.title
    readonly property bool routed: session.routeKnown && title !== "" && title === session.host.active
    // Routing is independent of the game choice, the edit target and whether
    // a device has confirmed output. A requested pin may still fail to save.
    readonly property string routeTag: {
        if (!title) return "";
        if (title === session.confirmedPin) return "Pinned";
        const tags = [];
        if (routed) tags.push("Active");
        if (title === session.host.pinned) {
            if (session.host.pinUnsaved && session.host.saveFailed) tags.push("Pin unsaved");
            else if (session.routeKnown) tags.push("Pin requested");
        }
        return tags.join(" · ");
    }
    readonly property bool active: routed && session.hasActivity
    readonly property int count: editing && session.saved ? (session.customized ? session.fields.length : 0) : cachedCount
    readonly property int marks: (active ? 1 : 0) | (count > 0 ? 2 : 0)
    readonly property string activityHint: session.host.serviceStopped ? "service stopped"
        : !session.routeKnown ? "waiting for the active profile"
        : active ? "device activity confirmed for this profile"
        : routed ? "current profile, no confirmed device activity"
        : "activity follows " + session.host.active
    readonly property string customHint: count < 0 ? "settings unavailable"
        : count === 0 ? "no local changes"
        : count + (count === 1 ? " local setting" : " local settings") + " in this profile"

    // A panel lock can redirect a gesture to a profile outside the editor.
    // Watch only that profile's own count, without loading its settings.
    readonly property bool needsCount: title !== "" && !(editing && session.saved) && !session.host.loading
    property int cachedCount: -1
    function refresh() {
        cachedCount = needsCount ? session.host.cachedFieldCount(profileIndex) : -1;
    }
    onTitleChanged: refresh()
    onNeedsCountChanged: refresh()
    readonly property Connections updates: Connections {
        target: item.needsCount ? item.session.host : null
        function onCachedFieldCountChanged(index, count) {
            if (index === item.profileIndex)
                item.cachedCount = count;
        }
    }
}

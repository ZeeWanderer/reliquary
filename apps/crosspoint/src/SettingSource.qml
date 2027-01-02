pragma ComponentBehavior: Bound
import QtQuick

Cap {
    id: source
    required property Session session
    required property string setting
    objectName: "source_" + setting
    enabled: setting in session.local
    text: session.source(setting) + (enabled ? " ↶" : "")
    hint: session.sourceHint(setting)
    Accessible.name: setting + ", " + text
    // A reset belongs to the override shown when the key went down.
    // The same key may stay enabled after changing profiles.
    property var original
    readonly property string destination: session.settingDestination(setting)
    onPressed: original = session.local[setting]
    onDestinationChanged: original = undefined
    onCanceled: original = undefined
    onClicked: {
        const previous = original;
        original = undefined;
        if (previous !== undefined && session.equal(previous, session.local[setting]))
            session.change(setting, undefined);
    }
    width: 74
    height: 27
    size: 13
    ink: enabled ? "#ffc38f" : "#bcc9d1"
    plastic: enabled ? "#353e46" : "#242c32"
}

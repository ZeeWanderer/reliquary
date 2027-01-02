pragma ComponentBehavior: Bound
import QtQuick

FloatingPanel {
    id: panel
    required property Session session
    signal quitRequested()
    readonly property var host: session.host
    readonly property string editing: session.profile.title
    readonly property bool mine: host.pinned === editing
    readonly property bool otherPin: !!host.pinned && !mine
    readonly property bool canPin: !session.defaults && !session.variant.disabled && session.canRoute
    readonly property int activeIndex: host.titles.indexOf(host.active)
    property bool replacing: false
    readonly property string requested: host.pinned
    onRequestedChanged: replacing = false
    onEditingChanged: replacing = false
    onCanPinChanged: replacing = false
    onOpened: replacing = false
    function routeStatus() {
        if (!session.routeKnown || session.pinPending || host.pinUnsaved) return session.switchingStatus
        if (host.activePinned) return "Pinned across games"
        if (host.demo) return "Simulated focus"
        if (host.listening) return "Following the foreground application"
        return host.following ? "KWin unavailable   ·   Using Desktop" : "Manual switching"
    }
    width: 412
    height: column.implicitHeight + 38
    contentItem: Column {
        id: column
        spacing: 12
        Ink {
            text: "Active profile"
            stamp: true
        }
        Well {
            width: parent.width
            height: 69
            base: "#112427"
            Column {
                x: 13
                y: 10
                width: parent.width - 26
                spacing: 4
                Ink {
                    width: parent.width
                    objectName: "routeName"
                    text: panel.session.routeLabel
                    Help { text: parent.truncated ? parent.text : "" }
                    display: true
                    font.pixelSize: 18
                }
                Ink {
                    width: parent.width
                    objectName: "routeStatus"
                    text: panel.routeStatus()
                    font.pixelSize: 13
                    color: "#c2d0d0"
                }
            }
        }
        Ink {
            width: parent.width
            text: (panel.session.variant.disabled ? "Disabled   ·   " : "Editing   ·   ") + panel.editing
            Help { text: parent.truncated ? parent.text : "" }
        }
        Row {
            spacing: 7
            Cap {
                width: 184
                text: panel.mine ? "Unpin profile" : "Pin edited profile"
                objectName: "pin"
                enabled: panel.canPin
                latched: panel.replacing || panel.mine
                hint: panel.session.defaults ? "Defaults supply settings to the other profiles."
                    : panel.session.variant.disabled ? "Enable this profile in Variants first."
                    : panel.replacing ? "Choose Replace pin or Cancel."
                    : panel.mine ? "Return to automatic switching or Desktop."
                    : "Keep " + panel.editing + " active across all games."
                onClicked: {
                    if (panel.otherPin)
                        panel.replacing = true;
                    else
                        panel.host.pin(panel.mine ? "" : panel.editing);
                }
            }
            Cap {
                width: 192
                objectName: panel.replacing ? "replacePin" : "editActive"
                text: panel.replacing ? "Replace pin" : "Edit active profile"
                orange: panel.replacing
                hint: panel.replacing ? "Replace " + panel.host.pinned + " with " + panel.editing + "."
                    : "Edit the active profile without changing the pin."
                enabled: panel.replacing ? panel.canPin && panel.otherPin
                    : panel.session.routeKnown && panel.activeIndex >= 0 && panel.editing !== panel.host.active && !panel.session.pinPending
                onClicked: {
                    if (panel.replacing) {
                        panel.host.pin(panel.editing);
                    } else {
                        panel.session.choose(panel.activeIndex);
                        if (panel.session.current === panel.activeIndex)
                            panel.close();
                    }
                }
            }
        }
        Cap {
            width: parent.width
            objectName: panel.replacing ? "cancelPin" : "clearPin"
            visible: panel.otherPin
            enabled: panel.session.canRoute
            text: panel.replacing ? "Cancel" : "Clear pin"
            hint: !enabled ? panel.session.switchingStatus || "Wait for profile settings to load."
                : panel.replacing ? "Keep the current pin." : "Release the pin and return to the previous switching mode."
            onClicked: panel.replacing ? panel.replacing = false : panel.host.pin("")
        }
        Trim {
            width: parent.width
        }
        Column {
            visible: !panel.host.demo
            width: parent.width
            spacing: 8
            Ink {
                objectName: "followStatus"
                width: parent.width
                height: 38
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                text: panel.session.followHint
                font.pixelSize: 14
            }
            Cap {
                width: parent.width
                objectName: "follow"
                enabled: panel.session.canRoute
                latched: panel.session.preferencesKnown && panel.host.automatic
                text: "Follow games" + (!panel.session.preferencesKnown ? "" : latched ? "   ·   On" : "   ·   Off")
                hint: panel.session.followHint
                Accessible.role: Accessible.CheckBox
                Accessible.checkable: true
                Accessible.checked: latched
                onClicked: panel.host.follow(!panel.host.automatic)
            }
        }
        Row {
            visible: panel.host.demo
            spacing: 7
            Cap {
                width: 184
                objectName: "simulateGame"
                text: "Simulate game"
                enabled: panel.session.game
                hint: enabled ? "Preview the game as the active application." : "Select a game profile to simulate it."
                onClicked: panel.host.simulate(panel.session.current)
            }
            Cap {
                width: 192
                objectName: "simulateDesktop"
                text: "Simulate Desktop"
                onClicked: panel.host.simulate(panel.host.desktop)
            }
        }
        Cap {
            objectName: "quitCrosspoint"
            width: parent.width
            text: "Quit Crosspoint"
            hint: "Review unsaved changes, then close the editor and stop the tray."
            onClicked: {
                panel.close();
                panel.quitRequested();
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property Session session
    signal back()
    readonly property var host: session.host
    readonly property string unit: session.selectedDevice.uid
    readonly property var reading: host.headsetState.unit === unit ? host.headsetState : ({})
    readonly property bool busy: !!host.headsetState.busy
    readonly property bool away: !session.selectedDevice.online || session.selectedDevice.presence === "receiverOnly"
    readonly property bool ready: !away && !busy && !reading.error && reading.gains?.length === 5
        && reading.widths?.length === 5 && reading.savedGains?.length === 5 && reading.savedWidths?.length === 5
    readonly property int differences: ready ? session.frequencies.filter((hz, i) =>
        session.edits["eq" + hz] !== reading.savedGains[i]).length : 0
    Component.onCompleted: host.readHeadsetEq(unit)

    Cap {
        objectName: "backToProfileEq"
        width: 138
        height: 39
        text: "‹  Profile EQ"
        hint: "Return to the five profile faders."
        onClicked: panel.back()
    }
    Cap {
        objectName: "refreshHeadsetEq"
        anchors.right: parent.right
        width: 108
        height: 39
        text: "Refresh"
        enabled: !panel.busy
        hint: panel.busy ? "Wait for the headset check to finish."
            : "Read both headset curves again. This leaves the headset and profile unchanged."
        onClicked: panel.host.readHeadsetEq(panel.unit)
    }
    Well {
        id: comparison
        y: 52
        width: parent.width
        height: parent.height - y - 86
        base: "#0d1e21"
        readonly property int profile: Math.round(width * .18)
        readonly property int current: Math.round(width * .39)
        readonly property int saved: Math.round(width * .69)
        Ink {
            x: 12
            y: 15
            stamp: true
            text: "Hz"
        }
        Ink {
            x: comparison.profile
            y: 15
            stamp: true
            text: "Profile"
            Help { text: "Software EQ in " + panel.host.titles[panel.session.current] }
        }
        Ink {
            x: comparison.current
            y: 15
            stamp: true
            text: "Current"
            Help { text: "The EQ currently in use on the headset, independent of software EQ." }
        }
        Ink {
            x: comparison.saved
            y: 15
            stamp: true
            text: "Saved"
            Help { text: "The EQ stored on the headset. Editing the profile leaves it unchanged." }
        }
        Repeater {
            model: panel.session.frequencies
            Item {
                id: band
                required property int index
                required property int modelData
                readonly property string key: "eq" + modelData
                width: comparison.width
                height: Math.floor((comparison.height - 48) / 5)
                y: 37 + index * height
                Rectangle {
                    x: 14
                    width: parent.width - 28
                    height: 1
                    color: "#244041"
                }
                Ink {
                    x: 12
                    height: parent.height
                    text: band.modelData
                    display: true
                    color: "#b0cbc7"
                    font.pixelSize: 14
                }
                Ink {
                    objectName: "profileGain_" + band.modelData
                    x: comparison.profile
                    height: parent.height
                    display: true
                    font.pixelSize: 14
                    color: panel.ready && panel.session.edits[band.key] !== panel.reading.savedGains[band.index]
                        ? "#ffbd93" : "#94eed8"
                    text: panel.session.format(band.key, panel.session.edits[band.key])
                }
                Repeater {
                    model: ["onboard", "saved"]
                    Item {
                        id: curve
                        required property string modelData
                        readonly property bool saved: modelData === "saved"
                        x: saved ? comparison.saved : comparison.current
                        width: saved ? band.width - x - 10 : comparison.saved - x - 8
                        height: band.height
                        Ink {
                            objectName: curve.modelData + "Gain_" + band.modelData
                            height: parent.height
                            display: true
                            font.pixelSize: 13
                            text: panel.ready ? panel.session.format(band.key,
                                (curve.saved ? panel.reading.savedGains : panel.reading.gains)[band.index]) : "—"
                        }
                        Ink {
                            objectName: curve.modelData + "Width_" + band.modelData
                            x: Math.min(54, curve.width - implicitWidth)
                            height: parent.height
                            display: true
                            font.pixelSize: 11
                            color: "#b0cbc7"
                            text: panel.ready ? "Q " + (curve.saved ? panel.reading.savedWidths : panel.reading.widths)[band.index] : ""
                            Help { text: "Higher Q affects a narrower frequency range." }
                        }
                    }
                }
            }
        }
    }
    Ink {
        objectName: "headsetEqSummary"
        width: parent.width
        anchors.bottom: parent.bottom
        height: 76
        wrapMode: Text.WordWrap
        maximumLineCount: 4
        font.pixelSize: 14
        color: panel.away || panel.reading.error ? "#ffbd93" : "#c4d0d6"
        text: {
            if (panel.away)
                return "Turn on the headset in LIGHTSPEED mode, then refresh. The Profile column still shows your software EQ."
            if (panel.busy)
                return "Reading the headset…";
            if (!panel.ready)
                return panel.reading.error || "Refresh to compare the headset and profile.";
            const result = panel.differences === 0 ? "All profile gains match the saved EQ."
                : panel.differences === 1 ? "One profile gain differs from the saved EQ."
                : panel.differences + " profile gains differ from the saved EQ.";
            return result + "\nProfile Q is 1. Bypass leaves headset EQ on.";
        }
        Help { text: parent.text }
    }
}

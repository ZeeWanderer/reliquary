pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: equalizer
    required property Session session
    required property var curves
    signal curvesRequested()
    signal onboardRequested()
    readonly property bool edited: session.frequencies.some(hz => ("eq" + hz) in session.local)
    Choice {
        objectName: "eqPreset"
        // All five bands belong to the same panel lock.
        destination: equalizer.session.settingDestination("eq" + equalizer.session.frequencies[0])
        width: equalizer.width - 107
        height: 41
        labels: equalizer.curves.map(curve => curve.name)
        marks: equalizer.session.marks("equalizer")
        activityHint: marks & 1 ? "EQ applied on the 7.1 output" : ""
        branchMarks: equalizer.curves.map(curve => (marks & 1) &&
            curve.name === equalizer.session.host.output[equalizer.session.selectedUid + "/equalizerName"] ? 1 : 0)
        current: equalizer.curves.findIndex(curve => curve.gains.every((level, i) =>
            equalizer.session.edits["eq" + equalizer.session.frequencies[i]] === level))
        text: (labels[current] ?? "Custom") + "  ▾"
        hint: "Apply a five-band Pro curve. Boosting a band lowers overall gain. Undo all five bands together with Ctrl+Z."
        onChosen: index => equalizer.session.equalize(equalizer.curves[index].gains)
    }
    Cap {
        objectName: "clearEQ"
        width: 99
        height: 41
        anchors.right: parent.right
        text: equalizer.session.defaults ? "Reset EQ" : "Inherit EQ"
        enabled: equalizer.edited
        hint: "Restore all five inherited bands. Other settings stay unchanged."
        onClicked: equalizer.session.equalize(null)
    }
    Column {
        y: 51
        width: parent.width
        Repeater {
            model: equalizer.session.frequencies
            Item {
                id: band
                required property int modelData
                readonly property string field: "eq" + modelData
                width: equalizer.width
                height: Math.floor((equalizer.height - 98) / 5)
                StateLamps {
                    id: lamps
                    objectName: "bandState_" + band.field
                    marks: equalizer.session.settingMarks(band.field)
                    activityHint: marks & 1 ? "band applied on the 7.1 output" : ""
                    anchors.verticalCenter: parent.verticalCenter
                }
                Ink {
                    x: 20
                    width: 64
                    height: parent.height
                    font.pixelSize: 14
                    text: band.modelData + " Hz"
                }
                Help {
                    anchors.rightMargin: band.width - slider.x
                    text: slider.Accessible.name + "\n" + lamps.description
                }
                Fader {
                    id: slider
                    objectName: band.field
                    x: 85
                    anchors.verticalCenter: parent.verticalCenter
                    width: band.width - 228
                    from: -12
                    to: 12
                    destination: equalizer.session.settingDestination(band.field)
                    acceptedValue: equalizer.session.edits[band.field]
                    Accessible.name: equalizer.session.title(band.field)
                    Accessible.description: lamps.description
                    onCommit: value => equalizer.session.change(band.field, Math.round(value))
                }
                Ink {
                    x: band.width - 137
                    width: 55
                    height: parent.height
                    display: true
                    font.pixelSize: 13
                    text: equalizer.session.format(band.field, Math.round(slider.preview))
                }
                SettingSource {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 78
                    height: 33
                    setting: band.field
                    session: equalizer.session
                }
            }
        }
    }
    Cap {
        id: saved
        objectName: "savedCurves"
        anchors.bottom: parent.bottom
        width: Math.floor((parent.width - 8) / 2)
        height: 40
        text: "My curves"
        hint: "Save these five levels or use a curve from another profile."
        onClicked: equalizer.curvesRequested()
    }
    Cap {
        objectName: "onboardEq"
        anchors.left: saved.right
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 40
        text: "Onboard EQ"
        hint: "Compare the headset’s current and saved EQ with this profile."
        onClicked: equalizer.onboardRequested()
    }
}

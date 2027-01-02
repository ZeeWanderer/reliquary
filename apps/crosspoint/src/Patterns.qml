pragma ComponentBehavior: Bound
import QtQuick

Well {
    id: panel
    required property Session session
    signal animate()
    signal sampler()
    readonly property bool ripple: pattern === "keyboardRipple"
    readonly property bool offered: !!session.host.output.deviceEffects
    readonly property var names: ["fixed", "off", "breathe", "cycle", "wave", "dual", "scanner", "starlight", "animation", "audio", "screen",
        ...(offered || ripple ? ["keyboardRipple"] : [])]
    readonly property string pattern: session.pattern
    readonly property bool screenEffect: pattern === "screen"
    readonly property bool spectrum: pattern === "wave" || pattern === "cycle"
    readonly property bool audio: pattern === "audio"
    readonly property bool timed: pattern !== "fixed" && pattern !== "off" && pattern !== "animation" && !audio && !screenEffect
    readonly property bool secondary: ["dual", "scanner", "starlight"].includes(pattern)
    readonly property string timeField: pattern === "starlight" ? "starPeriod" : ripple ? "ripplePeriod" : "period"
    radius: 8
    Column {
        x: 10
        y: 10
        width: panel.width - 20
        spacing: panel.ripple ? 4 : 6
        Item {
            width: parent.width
            height: 27
            Ink { stamp: true; text: "Effect"; height: parent.height }
            SettingSource { anchors.right: parent.right; session: panel.session; setting: "pattern" }
        }
        Choice {
            objectName: "pattern"
            destination: panel.session.settingDestination("pattern")
            branchMarks: panel.names.map(name => panel.session.marks("patterns/" + name))
            width: parent.width
            height: 39
            labels: ["Fixed", "Off", "Breathing", "Color cycle", "Color wave", "Two colors", "Scanner", "Starlight", "Animation…", "Audio visualizer", "Screen sampler",
                ...(panel.offered || panel.ripple ? ["Keyboard ripple"] : [])]
            current: panel.names.indexOf(panel.pattern)
            onChosen: index => panel.names[index] === "animation" ? panel.animate() : panel.session.change("pattern", panel.names[index])
            hint: panel.session.local.syncLighting ? "Change the effect on linked keyboards. Starlight, animation, audio, screen and keyboard ripple unlink this keyboard."
                : "Choose the background effect. Painted keys keep their colors."
        }
        Loader {
            width: parent.width
            active: panel.screenEffect
            visible: active
            sourceComponent: Column {
                spacing: 7
                Row {
                    spacing: 5
                    NavigationKey {
                        marks: panel.session.settingMarks("sampler")
                        objectName: "editSampler"
                        text: "Edit regions…"
                        size: 13
                        width: panel.width - 99
                        height: 36
                        hint: "Choose screen areas and connect each area to keys."
                        onClicked: panel.sampler()
                    }
                    SettingSource { session: panel.session; setting: "sampler"; height: 36 }
                }
                Item {
                    width: parent.width
                    height: 27
                    id: boostLabel
                    Ink { stamp: true; text: "Boost"; height: parent.height }
                    Ink { x: 57; display: true; font.pixelSize: 14; text: Math.round(boost.preview) + "%"; height: parent.height }
                    StateLamps {
                        id: boostMarks
                        objectName: "screenBoostMarks"
                        anchors.right: boostSource.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        marks: panel.session.settingMarks("screenBoost")
                    }
                    Help {
                        anchors.rightMargin: parent.width - boostSource.x
                        companion: boost
                        text: boost.Accessible.name + "\n" + boostMarks.description
                    }
                    SettingSource { id: boostSource; anchors.right: parent.right; session: panel.session; setting: "screenBoost" }
                }
                Fader {
                    id: boost
                    valueLabel: boostLabel
                    objectName: "screenBoost"
                    width: parent.width
                    height: 35
                    destination: panel.session.settingDestination("screenBoost")
                    acceptedValue: panel.session.edits.screenBoost
                    Accessible.name: "Screen color boost"
                    Accessible.description: boostMarks.description
                    onCommit: level => panel.session.change("screenBoost", level)
                }
                Row {
                    spacing: 5
                    NavigationKey {
                        marks: panel.session.settingMarks("screenSmooth")
                        objectName: "screenSmooth"
                        text: "Smoothing"
                        size: 13
                        width: panel.width - 99
                        height: 36
                        latched: panel.session.edits.screenSmooth
                        hint: "Blend consecutive samples to soften abrupt changes."
                        onClicked: panel.session.change("screenSmooth", !latched)
                    }
                    SettingSource { session: panel.session; setting: "screenSmooth"; height: 36 }
                }
            }
        }
        Loader {
            width: parent.width
            active: panel.audio
            visible: active
            height: panel.height - 98
            sourceComponent: Visualizer { session: panel.session }
        }
        EffectTime {
            visible: panel.timed
            width: parent.width
            session: panel.session
            spacing: panel.ripple ? 4 : 6
            field: panel.timeField
            label: panel.ripple ? "Step" : panel.pattern === "starlight" ? "Fade" : "Cycle"
        }
        Item {
            visible: panel.spectrum || panel.ripple
            width: parent.width
            height: 27
            Ink {
                objectName: "saturationLabel"
                anchors.left: parent.left
                anchors.right: percentage.left
                anchors.rightMargin: 5
                height: parent.height
                stamp: true
                text: "Saturation"
                font.letterSpacing: width < 88 ? 0.3 : 1.7
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 9
            }
            Ink {
                id: percentage
                width: 36
                horizontalAlignment: Text.AlignRight
                anchors.right: source.left
                anchors.rightMargin: 6
                height: parent.height
                display: true
                font.pixelSize: 14
                text: Math.round(saturation.preview) + "%"
            }
            SettingSource { id: source; anchors.right: parent.right; session: panel.session; setting: "saturation" }
        }
        Fader {
            id: saturation
            valueLabel: percentage
            objectName: "saturation"
            visible: panel.spectrum || panel.ripple
            width: parent.width
            height: 35
            destination: panel.session.settingDestination("saturation") + "/" + panel.pattern
            acceptedValue: panel.session.edits.saturation
            Accessible.name: "Color saturation"
            onCommit: level => panel.session.change("saturation", level)
        }
        Row {
            visible: panel.pattern === "wave"
            spacing: 5
            Choice {
                objectName: "waveDirection"
                destination: panel.session.settingDestination("waveDirection")
                width: panel.width - 99
                height: 36
                readonly property var directions: panel.session.profile.waveDirections
                labels: directions.map(name => panel.session.waveLabels[name])
                current: directions.indexOf(panel.session.edits.waveDirection)
                Accessible.name: "Color wave direction: " + (labels[current] ?? "Choose")
                hint: "Choose the direction colors travel. Center out spreads toward both sides. Center in meets in the middle."
                onChosen: index => panel.session.change("waveDirection", directions[index])
            }
            SettingSource { session: panel.session; setting: "waveDirection"; height: 36 }
        }
        Row {
            visible: panel.pattern === "cycle"
            spacing: 5
            Cap {
                objectName: "reverse"
                width: panel.width - 99
                height: 36
                latched: panel.session.edits.reverse
                text: latched ? "Reverse" : "Forward"
                hint: "Reverse the direction of the color sequence."
                onClicked: panel.session.change("reverse", !latched)
            }
            SettingSource { session: panel.session; setting: "reverse"; height: 36 }
        }
        Item {
            visible: panel.pattern === "starlight"
            width: parent.width
            height: 27
            Ink { stamp: true; text: "Stars"; height: parent.height }
            Ink {
                id: starsLabel
                x: 53
                height: parent.height
                text: Math.round(count.preview)
                display: true
            }
            SettingSource { anchors.right: parent.right; session: panel.session; setting: "stars" }
        }
        Fader {
            id: count
            valueLabel: starsLabel
            objectName: "stars"
            visible: panel.pattern === "starlight"
            width: parent.width
            height: 35
            from: 5
            to: 100
            destination: panel.session.settingDestination("stars")
            acceptedValue: panel.session.edits.stars
            Accessible.name: "Star count"
            onCommit: value => panel.session.change("stars", value)
        }
        Ink {
            objectName: "patternHelp"
            visible: !panel.audio && !panel.screenEffect && panel.pattern !== "animation" && (panel.ripple || !panel.timed || panel.pattern === "dual" || panel.pattern === "scanner" || panel.pattern === "breathe")
            width: parent.width
            height: panel.ripple ? Math.min(56, panel.height - parent.y - y - 6) : 68
            wrapMode: Text.WordWrap
            font.pixelSize: 14
            color: "#c4cdd0"
            text: panel.pattern === "off" ? "Lighting and typing are off. Your colors are saved."
                : !panel.ripple ? "Painted keys keep their own colors. Typing effects play over the background."
                : !panel.offered ? "Background only. Device effects are off."
                : panel.session.edits.typing !== "off" ? "Set Typing to Off for keyboard ripple."
                : Object.keys(panel.session.resolved.painted).length ? "Key colors override ripple. Clear paint to use the effect."
                : !panel.session.host.output.unlocked ? "Unlock Plasma to start ripple."
                : "The keyboard reacts without typing access."
        }
        Ink {
            visible: panel.pattern === "animation"
            width: parent.width
            height: 47
            wrapMode: Text.WordWrap
            display: true
            font.pixelSize: 14
            text: panel.session.format("pattern", panel.session.edits.pattern)
        }
        Cap {
            objectName: "animate"
            visible: !panel.timed && !panel.audio && !panel.screenEffect
            width: parent.width
            height: 39
            text: panel.pattern === "animation" ? "Edit animation…" : "Animations…"
            hint: "Paint a sequence of frames or load a saved animation."
            onClicked: panel.animate()
        }
    }
}

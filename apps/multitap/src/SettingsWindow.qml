pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel
import Reliquary.Desktop

ApplicationWindow {
    id: prefs
    required property Window host
    required property var light
    readonly property var pads: host.session.gamepad
    readonly property bool installed: host.panel.launchOption.length>0
    readonly property var setup: host.panel.controllerSetup
    readonly property string contextKey: host.session.connected ? "connected/" + (host.session.game || "") : ""
    readonly property bool linked: setup.scope==="linked"
    readonly property bool canLink: setup.scope==="available" && setup.files==="ready" && setup.python && setup.bubblewrap
    readonly property bool scopeSelected: setup.option==="scope" || setup.option==="noscope"
    property bool checking: false
    property bool ordering: false
    readonly property bool canOrder: (!!host.session.canOrder || !!pads?.canHandoff) && !(pads?.selected ?? pads?.enabled)
    readonly property bool profile: setup.sessionGame===(host.session.game || "") && (!!setup.title || host.panel.demo)
    onCanOrderChanged: if (!canOrder) ordering=false
    onContextKeyChanged: {
        ordering=false
        checking=false
        if (scope?.showing) scope.item.close()
        if (visible) refresh.restart()
    }
    Connections {
        target: prefs.host.panel
        function onScopeFinished(success) {
            if (!success) failure.restart()
        }
    }
    Timer { id: failure; interval: 5000 }
    onActiveChanged: if (active) refresh.restart()
    onVisibleChanged: if (visible) refresh.restart()
    Timer {
        id: refresh
        interval: 60
        onTriggered: if (prefs.visible) prefs.host.panel.checkControllers()
    }
    objectName: "settingsWindow"
    title: "Multitap settings"
    flags: Qt.Window | Qt.FramelessWindowHint
    transientParent: host
    color: "transparent"; background: null
    width: 536; height: 550
    minimumWidth: 536; maximumWidth: 536
    minimumHeight: 550; maximumHeight: 550
    font: host.font
    palette: host.palette
    onClosing: {
        ordering=false
        checking=false
        filter.popup.close()
        group.popup.close()
        slotCheck.popup.close()
        if (report.showing) report.item.close()
        if (scope?.showing) scope.item.close()
        failure.stop()
        copied.stop()
    }
    Shortcut {
        sequence: "Escape"
        enabled: !filter.popup.visible && !group.popup.visible && !slotCheck.popup.visible && !report.showing && !scope.showing
        onActivated: {
            if (prefs.ordering) prefs.ordering=false
            else if (prefs.checking) prefs.checking=false
            else prefs.close()
        }
    }
    Housing {
        anchors.fill: parent; heading: "SETTINGS"; host: prefs
        onMinimize: prefs.showMinimized()
    }
    component LabelPrint: Legend {
        font.pixelSize: 12; font.letterSpacing: 1.35; font.weight: Font.Black; color: "#e1e1ec"
        style: Text.Sunken; styleColor: "#72000000"
    }
    Item {
        anchors.fill: parent
        visible: !prefs.checking && !prefs.ordering
        LabelPrint { x: 30; y: 68; text: "GENERAL" }
        Recess {
            x: 26; y: 92; width: parent.width-52; height: 188; liningColor: "#2b2c36"
            Legend {
                x: 18; y: 18
                text: "Friends on startup"; font.pixelSize: 16; font.bold: true; color: "#f6f4ff"
            }
            Choice {
                id: filter
                objectName: "startupFilter"
                Accessible.name: "Friends on startup"
                width: 160; faceHeight: 33; anchors.right: parent.right; anchors.rightMargin: 16; y: 11
                model: ["All","Online","Favorites"]
                currentIndex: prefs.host.panel.startupFilter
                onActivated: prefs.host.panel.startupFilter=currentIndex
            }
            Rectangle { x: 16; y: 57; width: parent.width-32; height: 1; color: "#17181f" }
            Legend {
                x: 18; y: 69
                text: "Auto-create group"; font.pixelSize: 16; font.bold: true; color: "#f6f4ff"
            }
            Legend {
                x: 18; y: 91
                text: "Prepare host controls at game launch."
                font.pixelSize: 14; color: "#cecedc"
            }
            Choice {
                id: group
                objectName: "autoGroup"
                Accessible.name: "Auto-create Remote Play group at game launch"
                width: 160; faceHeight: 33; anchors.right: parent.right; anchors.rightMargin: 16; y: 73
                model: ["Off","On"]
                currentIndex: prefs.host.panel.autoGroup ? 1 : 0
                onActivated: prefs.host.panel.autoGroup=currentIndex===1
            }
            Rectangle { x: 16; y: 120; width: parent.width-32; height: 1; color: "#17181f" }
            Legend {
                x: 18; y: 132
                text: "Check controller slots"; font.pixelSize: 16; font.bold: true; color: "#f6f4ff"
            }
            Legend {
                x: 18; y: 154
                text: "Flag pads without a Steam slot in Separate."
                font.pixelSize: 14; color: "#cecedc"
            }
            Choice {
                id: slotCheck
                objectName: "checkSlots"
                Accessible.name: "Check controller slots in Separate"
                width: 160; faceHeight: 33; anchors.right: parent.right; anchors.rightMargin: 16; y: 136
                model: ["Off","On"]
                currentIndex: prefs.host.panel.checkSlots ? 1 : 0
                onActivated: prefs.host.panel.checkSlots=currentIndex===1
            }
        }
        LabelPrint { x: 30; y: 302; text: "CONTROLLERS" }
        Recess {
            id: controllers
            readonly property bool actions: prefs.profile || check.canTest
            x: 26; y: 326; width: parent.width-52; height: parent.height-y-77; liningColor: "#2b2c36"
            RosterLine {
                x: 18; anchors.verticalCenter: status.verticalCenter; width: parent.width-148
                color: "#faf9ff"; font.pixelSize: 16; font.weight: Font.Bold
                objectName: "profileTitle"
                text: prefs.profile && prefs.setup.title ? prefs.setup.title : prefs.host.session.title || "Shared controller"
            }
            Rectangle {
                id: status
                anchors.right: parent.right; anchors.rightMargin: 18; y: controllers.actions ? 14 : 40
                width: 107; height: 25; radius: 6
                color: "#141d20"; border.color: "#111418"
                Legend {
                    objectName: "adapterStatus"
                    anchors.centerIn: parent; font.pixelSize: 12; font.bold: true; font.family: "Liberation Mono"
                    text: prefs.host.panel.demo?"DEMO":!prefs.profile?"SEPARATE":prefs.pads?.armed?"NEXT LAUNCH":
                          prefs.pads?.monitor?"TESTING":prefs.pads?.issue?"SKIPPED":
                          prefs.pads?.firstPad?"FIRST PAD":prefs.pads?.live?"LIVE PAD":prefs.pads?.available?"CONNECTED":
                          prefs.pads?.detected?"PAUSED":prefs.pads?.waiting?"WAITING":
                          prefs.setup.files && (prefs.setup.files!=="ready" || !prefs.setup.python || !prefs.setup.bubblewrap)?"CHECK":
                          prefs.scopeSelected && prefs.linked?"SET UP":prefs.scopeSelected?"SCOPEBUDDY":
                          prefs.setup.option==="matching"?"SET UP":prefs.setup.option==="other"?"CUSTOM":"IDLE"
                    color: prefs.pads?.issue?"#ffbb86":prefs.pads?.available?"#a2f4c4":"#b0b4c2"
                }
            }
            Legend {
                objectName: "controllerHint"
                x: 18; width: parent.width-36
                anchors.top: status.bottom; anchors.topMargin: 6
                anchors.bottom: controllers.actions ? testKey.top : parent.bottom
                anchors.bottomMargin: 10
                text: failure.running ? "Couldn’t change the ScopeBuddy profile. Check it and retry." :
                      prefs.pads?.monitor ? check.summary :
                      prefs.pads?.issue ? prefs.pads.issue :
                      prefs.pads?.awaitingAdapter ? "Waiting for the game’s launch adapter. Choose Separate to cancel." :
                      prefs.pads?.armed ? "Start the game in Steam. Choose Separate on the console to cancel." :
                      prefs.pads?.detected ? check.summary :
                      prefs.pads?.waiting ? "Launch checked. Focus the game to start controller polling." :
                      prefs.setup.game==="other" ? "Use a Steam game to set up controller sharing." :
                      prefs.setup.game==="none" ? "Connect to Steam to set up a shared controller." :
                      !prefs.profile ? "Checking controller setup…" :
                      !prefs.installed || (prefs.setup.files && prefs.setup.files!=="ready") ? "Rebuild Multitap to restore the launch helper." :
                      prefs.setup.python===false ? "Install Python 3 to use this launch option." :
                      prefs.setup.bubblewrap===false ? "Install Bubblewrap to use this launch option." :
                      prefs.setup.game==="idle" ? "In Steam, paste this in Properties → General → Launch Options.\nFor Proton games that use Steam Input actions." :
                      prefs.scopeSelected && prefs.linked ? "ScopeBuddy will load the adapter on the next launch." :
                      prefs.canLink ? "Use the existing ScopeBuddy launch option for this game." :
                      prefs.setup.scope==="occupied" ? "ScopeBuddy has a custom profile. Check it before making changes." :
                      prefs.setup.scope==="profile" ? "Launch the game once to initialize ScopeBuddy." :
                      prefs.setup.option==="other" ? "Custom launch options found. Check them in Steam." :
                      prefs.setup.option==="matching" ? (prefs.setup.game==="current" ? "Focus the game or restart it to load the adapter." : "Launch the game in Steam to connect.") :
                      prefs.setup.option==="missing" ? "Paste the launch option into this game’s properties in Steam." :
                      "Check this game’s launch options in Steam."
                color: "#cecedc"; font.pixelSize: 14; wrapMode: Text.Wrap
                maximumLineCount: 2; elide: Text.ElideRight
            }
            Key {
                objectName: prefs.linked || prefs.canLink ? "scopeProfile" : "copyLaunch"
                visible: prefs.profile
                x: 18; anchors.bottom: testKey.bottom; width: 189; glyph: copied.running?"check":""
                enabled: !prefs.setup.saving && (prefs.linked || (prefs.installed &&
                         (prefs.host.panel.demo || (prefs.setup.files==="ready" && prefs.setup.python && prefs.setup.bubblewrap))))
                face: "#b499ed"; ink: "#281f3e"
                text: prefs.setup.saving?"Saving…":prefs.linked?"Unlink ScopeBuddy":prefs.canLink?"Link ScopeBuddy":
                      copied.running?"Copied":"Copy launch option"
                onClicked: {
                    if (prefs.linked || prefs.canLink) scope.get().ask(!prefs.linked)
                    else if (prefs.host.panel.copyLaunchOption()) copied.restart()
                }
                Timer { id: copied; interval: 2000 }
            }
            Key {
                id: testKey
                objectName: "checkPads"
                anchors.right: parent.right; anchors.rightMargin: 18
                anchors.bottom: parent.bottom; anchors.bottomMargin: 18
                width: 178
                text: "Test controllers"
                visible: controllers.actions
                enabled: check.canTest
                onClicked: prefs.checking=true
            }
        }
    }
    SteamOrder {
        anchors.fill: parent
        host: prefs.host
        visible: prefs.ordering
        onBack: prefs.ordering=false
    }
    ControllerCheck {
        id: check
        anchors.fill: parent
        host: prefs.host
        visible: prefs.checking
        onBack: prefs.checking=false
    }
    CaseKey {
        x: 34; centerY: parent.height-45; width: 126
        visible: !prefs.checking && !prefs.ordering
        objectName: "diagnostics"; text: "Diagnostics"
        onClicked: report.get().open()
    }
    CaseKey {
        x: 194; centerY: parent.height-45; width: 178
        visible: !prefs.checking && !prefs.ordering && prefs.canOrder
        objectName: "steamOrder"; text: "Controller order"
        onClicked: prefs.ordering=true
    }
    CaseKey {
        x: parent.width-129; centerY: parent.height-45; width: 95
        objectName: "done"; text: "Done"
        onClicked: prefs.close()
    }
    PopupLoader {
        id: scope
        sourceComponent: ScopeProfile { panel: prefs.host.panel; parent: prefs.contentItem }
    }
    PopupLoader {
        id: report
        sourceComponent: CompatibilityReport { light: prefs.light; parent: prefs.contentItem }
    }
}

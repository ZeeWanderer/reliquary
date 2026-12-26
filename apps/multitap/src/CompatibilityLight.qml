pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Reliquary.Desktop

AbstractButton {
    id: lamp
    objectName: "compatibilityLight"
    required property var host
    readonly property var issues: host.session.apiIssues || []
    readonly property bool adapterOnly: issues.length === 1 && !!host.session.gamepad?.issue
    readonly property bool lit: issues.length > 0
    readonly property bool critical: lit && !host.session.sessions
    readonly property color ink: critical ? "#ff7770" : "#ffaf48"
    readonly property string summary: !host.session.connected ? "Steam connection unavailable" :
                                      critical ? "Hosting unavailable" :
                                      adapterOnly ? "Can’t combine controllers" : "Limited Remote Play support"
    enabled: lit
    focusPolicy: Qt.TabFocus
    Accessible.name: lit ? summary + ". Show compatibility details" : "No compatibility warnings"
    onClicked: report.get().open()
    onLitChanged: if (!lit && report?.showing) report.item.close()
    HoverHandler { id: pointer; enabled: lamp.lit; cursorShape: Qt.PointingHandCursor }
    ToolTip {
        visible: pointer.hovered && !lamp.down && !report.showing
        delay: 550
        background: PopupPanel { radius: 7; face: "#292934" }
        contentItem: Legend { text: lamp.summary + " · Details"; color: "#f5f3fb"; font.pixelSize: 13 }
    }

    // A fixed lens in a recessed collar. Only the fault state lights the glass.
    background: Item {
        Rectangle {
            anchors.centerIn: parent
            width: 28; height: 28; radius: 14
            visible: lamp.visualFocus; color: "transparent"; border.color: "#eee6ff"
        }
        Recess {
            anchors.centerIn: parent
            width: 22; height: 22; radius: 11; depth: 4; liningColor: "#181821"
            Rectangle {
                anchors.centerIn: parent
                width: 16; height: 16; radius: 8; antialiasing: true
                gradient: Gradient {
                    GradientStop { position: 0; color: lamp.lit ? Qt.lighter(lamp.ink,1.35) : "#60616c" }
                    GradientStop { position: 0.44; color: lamp.lit ? lamp.ink : "#31323d" }
                    GradientStop { position: 1; color: lamp.lit ? Qt.darker(lamp.ink,1.45) : "#20202a" }
                }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 1; width: 8; height: 3; radius: 1.5
                    color: lamp.lit ? "#70ffffff" : "#36ffffff"
                }
                Column {
                    visible: lamp.lit
                    anchors.centerIn: parent; spacing: 1
                    Rectangle { width: 2; height: 7; radius: 1; color: "#401d1d" }
                    Rectangle { width: 2; height: 2; radius: 1; color: "#401d1d" }
                }
            }
        }
    }
    PopupLoader {
        id: report
        sourceComponent: CompatibilityReport { light: lamp; parent: lamp.host.contentItem }
    }
}

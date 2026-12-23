pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel

Popup {
    id: report
    required property var light
    anchors.centerIn: parent
    width: Math.min(light.host.width-48, 408)
    padding: 20
    modal: true; focus: true
    Overlay.modal: Rectangle { radius: Faceplate.CornerRadius; color: "#78080910"; antialiasing: true }
    background: PopupPanel { radius: 18; face: "#393a47" }
    onOpened: { grip.home(); copy.text="Copy details"; done.forceActiveFocus() }

    contentItem: Column {
        spacing: 14
        Column {
            width: parent.width; spacing: 6
            Legend {
                text: "STEAM API"; color: "#d2d1e0"
                font.pixelSize: 11; font.letterSpacing: 1.4; font.weight: Font.Black
            }
            Legend {
                objectName: "compatibilitySummary"
                text: report.light.summary; color: report.light.ink
                font.pixelSize: 21; font.weight: Font.Bold
            }
            Legend {
                width: parent.width; wrapMode: Text.WordWrap; color: "#edecf6"
                text: !report.light.host.session.connected ? "Multitap couldn’t load a required Steam interface." :
                      report.light.critical ? "You can browse friends. Invitations and guest controls are unavailable." :
                      report.light.host.friendsOnly ? "This game needs desktop sharing. You can still host supported Steam games." :
                      report.light.host.session.devices!==7 ? "Multitap can’t change the listed input permissions. Check Steam’s Remote Play Together panel if available." :
                      "Session management is available. Some Steam features are limited."
            }
        }
        Recess {
            width: parent.width; radius: 10; liningColor: "#20212b"
            height: Math.min(rows.implicitHeight+12, Math.max(90,report.light.host.height-260), 325)
            Flickable {
                id: list
                objectName: "compatibilityList"
                anchors.fill: parent; anchors.margins: 6
                clip: true; boundsBehavior: Flickable.StopAtBounds
                contentWidth: width; contentHeight: rows.implicitHeight
                Column {
                    id: rows
                    x: 8; width: list.width-(grip.travel>0 ? 30 : 16)
                    Repeater {
                        model: report.light.issues
                        delegate: Column {
                            id: row
                            required property var modelData
                            required property int index
                            width: rows.width; spacing: 3
                            Rectangle { width: parent.width; height: 1; color: "#41424f"; visible: row.index>0 }
                            Legend {
                                topPadding: 6; font.bold: true; color: "#f4f3fc"
                                text: row.modelData.feature
                            }
                            Legend {
                                width: parent.width; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10
                                text: row.modelData.api; color: "#d4c2ff"
                                font.family: "Liberation Mono"; font.pixelSize: 12
                            }
                            Legend {
                                width: parent.width; wrapMode: Text.WordWrap; bottomPadding: 6
                                text: row.modelData.reason; color: "#c4c4d0"; font.pixelSize: 14
                            }
                        }
                    }
                }
            }
            ScrollGrip { id: grip; view: list; anchors.fill: parent }
        }
        Row {
            spacing: 12
            Key {
                id: copy
                objectName: "copyCompatibility"; width: 146; text: "Copy details"
                onClicked: { report.light.host.panel.copyCompatibility(); text="Copied" }
            }
            Key {
                id: done
                objectName: "dismissCompatibility"
                width: report.availableWidth-copy.width-parent.spacing; text: "Done"
                face: "#b499ed"; ink: "#241b38"; onClicked: report.close()
            }
        }
    }
}

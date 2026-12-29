pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel

Popup {
    id: dialog
    required property var panel
    property bool linkProfile: false
    function ask(enable) {
        linkProfile=enable
        open()
    }
    anchors.centerIn: parent
    width: 396; padding: 22
    modal: true; focus: true
    Overlay.modal: Rectangle { color: "#78080910"; radius: Faceplate.CornerRadius; antialiasing: true }
    background: PopupPanel { radius: 18; face: "#393a47" }
    onOpened: back.forceActiveFocus()
    contentItem: Column {
        spacing: 15
        Legend {
            text: dialog.linkProfile ? "Link ScopeBuddy?" : "Unlink ScopeBuddy?"
            color: "#f6f4ff"; font.pixelSize: 21; font.bold: true
        }
        Legend {
            width: parent.width; wrapMode: Text.WordWrap; color: "#edecf6"
            text: dialog.linkProfile ?
                "Create a ScopeBuddy profile for "+dialog.panel.controllerSetup.title+". It loads the controller adapter on the next launch for every Steam account on this desktop." :
                "Remove Multitap’s profile for "+dialog.panel.controllerSetup.title+". ScopeBuddy will skip this adapter on the next launch."
        }
        Legend {
            width: parent.width; wrapMode: Text.WordWrap; color: "#d4c4f4"
            text: "Steam launch options and the current session stay unchanged."
        }
        Row {
            spacing: 12
            Key {
                id: back; objectName: "scopeBack"
                width: 112; text: "Back"; onClicked: dialog.close()
            }
            Key {
                objectName: "scopeConfirm"
                width: dialog.availableWidth-124
                face: "#b499ed"; ink: "#281f3e"
                text: dialog.linkProfile ? "Create profile" : "Remove profile"
                enabled: dialog.panel.controllerSetup.scope===(dialog.linkProfile?"available":"linked")
                onClicked: {
                    dialog.close()
                    dialog.panel.configureScope(dialog.linkProfile)
                }
            }
        }
    }
}

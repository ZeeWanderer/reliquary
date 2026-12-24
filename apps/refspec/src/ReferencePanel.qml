pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Controls
import "Commands.js" as Commands

Controls.Popup {
    id: panel
    required property var host
    property Item caller
    property string action: ""
    property var browser
    property var keys: []
    objectName: "reference-"+action
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(action==="about" ? 380 : 615,host.width-40)
    height: Math.min(host.height-46,body.implicitHeight+2*padding)
    modal: true; focus: true; padding: 18
    closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside
    background: PopupFrame {}
    Controls.Overlay.modal: Rectangle { color: "#80090d10" }

    function present(name,source,rows) {
        caller=host.activeFocusItem
        action=name
        browser=source
        keys=rows
        contents.active=true
        open()
        if (contents.item?.begin) contents.item.begin()
        else done.forceActiveFocus(Qt.TabFocusReason)
    }
    onClosed: {
        contents.active=false
        browser=null
        keys=[]
        if (caller?.visible && caller.enabled) caller.forceActiveFocus()
        caller=null
    }
    contentItem: ColumnLayout {
        id: body
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: Commands.label(panel.action)
            font.pixelSize: 18; font.weight: Font.Black; color: "#ffc171"
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: "#42474e" }
        Loader {
            id: contents
            active: false
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
            Layout.preferredHeight: item?.preferredHeight ?? implicitHeight
            sourceComponent: panel.action==="shortcuts" ? help :
                             panel.action==="ssh" ? identities : panel.action==="about" ? about : error
        }
        Key {
            id: done
            objectName: "closeReference"
            Layout.alignment: Qt.AlignRight
            text: "Close"; onClicked: panel.close()
        }
    }
    Component { id: help; ShortcutList { entries: panel.keys } }
    Component { id: identities; SshIdentities { browser: panel.browser } }
    Component {
        id: about
        RowLayout {
            spacing: 18
            Image { source: "qrc:/refspec.svg"; sourceSize: Qt.size(76,76) }
            ColumnLayout {
                Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; text: "Refspec  " + Qt.application.version; objectName: "buildVersion"; font.bold: true; font.pixelSize: 18 }
                Label { text: "Git client for KDE Plasma" }
                Key {
                    objectName: "aboutProject"; text: "Reliquary"; symbol: "external"
                    hint: "Open the project on GitHub"
                    onClicked: Qt.openUrlExternally("https://github.com/ZeeWanderer/reliquary")
                }
            }
        }
    }
    Component {
        id: error
        Label { text: "Could not open the folder. Check its permissions and the default file manager."; wrapMode: Text.Wrap }
    }
}

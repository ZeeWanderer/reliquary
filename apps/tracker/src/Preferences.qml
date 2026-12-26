import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

PaperDialog {
    id: prefs
    required property var drawer
    objectName: "preferences"
    title: "Settings"
    width: 480
    property bool retry: false
    property bool batch: false
    function start(resume, all) {
        retry = resume
        batch = all
        error.text = ""
        key.clear()
        open()
        key.forceActiveFocus()
    }
    function save(remove) {
        if (!remove && !key.text.trim()) return
        if (!drawer.saveTmdbKey(remove ? "" : key.text)) {
            error.text = "Could not write your settings."
            return
        }
        close()
        if (!remove && retry) {
            if (batch) drawer.refreshVisible()
            else drawer.refresh()
        }
    }
    onClosed: key.clear()
    contentItem: ColumnLayout {
        spacing: 14
        RowLayout {
            Ink { text: "TMDB API key"; caps: true; font.pixelSize: 13 }
            Item { Layout.fillWidth: true }
            Ink { text: prefs.drawer.tmdbConfigured ? "Saved" : "Not set"; font.bold: true; color: "#3d6a56" }
        }
        Ink {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: "Tracker uses a TMDB API key to check TV episodes. It stays in your local user settings, outside the catalogue."
        }
        TextField {
            id: key; objectName: "tmdbKey"; Layout.fillWidth: true
            echoMode: TextInput.Password; selectByMouse: true; padding: 8
            placeholderText: prefs.drawer.tmdbConfigured ? "Paste a replacement key" : "Paste your TMDB API key"
            onAccepted: prefs.save(false)
            background: Rectangle { color: "#55ffffff"; border.color: "#987744"; radius: 3 }
        }
        Ink { id: error; color: "#a74025"; Layout.fillWidth: true; visible: !!text; wrapMode: Text.Wrap }
        RowLayout {
            PaperAction { visible: prefs.drawer.tmdbConfigured; treatment: PaperAction.Label; text: "Remove key"; onClicked: prefs.save(true) }
            PaperAction {
                visible: prefs.retry && prefs.batch; treatment: PaperAction.Label; text: "Skip series"
                onClicked: { prefs.close(); prefs.drawer.refreshVisible(true) }
            }
            Item { Layout.fillWidth: true }
            PaperAction { text: "Cancel"; treatment: PaperAction.Label; onClicked: prefs.close() }
            PaperAction {
                text: prefs.retry ? "Save and refresh" : "Save key"; treatment: PaperAction.Primary
                enabled: !!key.text.trim(); onClicked: prefs.save(false)
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Controls

ColumnLayout {
    id: identities
    required property var browser
    property bool loading: false
    property string warning: ""
    property string copied: ""
    property var entries: []
    readonly property var current: entries[list.currentIndex]
    readonly property int preferredHeight: current ? 350 : 152
    spacing: 9
    function begin() {
        loading=true
        copied=""
        refresh.forceActiveFocus()
        browser.loadPublicKeys()
    }
    Connections {
        target: identities.browser
        function onPublicKeysReady(rows,problem) {
            const name=identities.current?.name
            identities.warning=problem
            identities.entries=rows
            identities.loading=false
            list.currentIndex=rows.length ? Math.max(0,rows.findIndex(row=>row.name===name)) : -1
            if (identities.current) list.forceActiveFocus()
            else refresh.forceActiveFocus()
        }
    }
    RowLayout {
        Label { Layout.fillWidth: true; text: "Public keys in ~/.ssh"; color: "#c5cdd5" }
        Key {
            id: refresh
            objectName: "reloadIdentities"
            symbol: "refresh"; hint: "Rescan public keys"; enabled: !identities.loading
            onClicked: identities.begin()
        }
    }
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 52
        color: "#101517"; radius: 4; border.color: "#0a0c0f"
        ListView {
            id: list
            objectName: "identityRows"
            anchors.fill: parent; anchors.margins: 3; clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: identities.entries
            enabled: !identities.loading
            onCurrentIndexChanged: identities.copied=""
            delegate: Controls.AbstractButton {
                id: row
                required property int index
                required property var modelData
                objectName: "identity-"+index
                text: modelData.name
                Accessible.name: text+"  "+modelData.type
                focusPolicy: Qt.NoFocus
                width: rail.rowWidth; height: 35; leftPadding: 10; rightPadding: 10
                background: Rectangle {
                    color: row.ListView.isCurrentItem ? "#503e28" : row.hovered ? "#333940" : "#1b2125"
                    border.color: row.ListView.isCurrentItem && list.visualFocus ? "#ffbf66" : "transparent"
                }
                contentItem: RowLayout {
                    Label { Layout.fillWidth: true; text: row.text; elide: Text.ElideMiddle; color: row.ListView.isCurrentItem ? "#ffcb84" : "#e6e9ed" }
                    Label { Layout.maximumWidth: row.width*0.45; text: row.modelData.type; mono: true; font.pixelSize: 12 }
                }
                onClicked: { list.currentIndex=index; list.forceActiveFocus() }
            }
        }
        Rail { id: rail; view: list }
        Label {
            visible: !list.count
            objectName: "emptyIdentities"; anchors.centerIn: parent
            text: identities.loading ? "Reading public keys…" : "No public keys found in ~/.ssh"
        }
    }
    Label {
        Layout.fillWidth: true; visible: !!text
        text: identities.warning; color: "#ffbc99"; font.pixelSize: 13
    }
    Label {
        objectName: "fingerprint"; Layout.fillWidth: true; visible: !!identities.current
        text: identities.current?.fingerprint || ""; mono: true; font.pixelSize: 13; color: "#83dbcb"
    }
    Editor {
        objectName: "publicKey"
        Layout.fillWidth: true; Layout.preferredHeight: 79; visible: !!identities.current
        mono: true; readOnly: true; text: identities.current?.text || ""
    }
    RowLayout {
        visible: !!identities.current; enabled: !identities.loading
        Label { Layout.fillWidth: true; text: identities.copied; color: "#83dbcb" }
        Key {
            objectName: "copyFingerprint"; text: "Copy fingerprint"
            onClicked: { identities.browser.copyText(identities.current.fingerprint); identities.copied="Fingerprint copied" }
        }
        Key {
            objectName: "copyPublicKey"; text: "Copy public key"; kind: Key.Primary
            onClicked: { identities.browser.copyText(identities.current.text); identities.copied="Public key copied" }
        }
    }
}

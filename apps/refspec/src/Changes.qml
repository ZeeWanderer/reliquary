pragma ComponentBehavior: Bound
import QtQuick
import "Actions.js" as Actions
import QtQuick.Controls.Basic as Controls

Item {
    id: area
    required property var browser
    readonly property bool reviewing: files.activeFocus
    readonly property real offset: files.contentY-files.originY
    function restore(y) { files.forceLayout(); rail.seek(y) }
    function focusList() { files.forceActiveFocus() }
    Label {
        x: 13; height: 35; width: parent.width-24
        text: "■   CHANGED FILES   " + area.browser.files.length
        font.pixelSize: 11; font.weight: Font.Black; font.letterSpacing: 1; color: "#ffb652"
    }
    ListView {
        id: files
        objectName: "changes"
        anchors.fill: parent; anchors.topMargin: 35
        clip: true; model: area.browser.files
        currentIndex: area.browser.file
        keyNavigationEnabled: false
        boundsBehavior: Flickable.StopAtBounds
        function choose(index) {
            if (index<0 || index>=count) return
            forceActiveFocus()
            area.browser.compare(index)
        }
        function localKeys() { return Actions.fileKeys() }
        Keys.onUpPressed: choose(currentIndex-1)
        Keys.onDownPressed: choose(currentIndex+1)
        Keys.onReturnPressed: choose(Math.max(0,currentIndex))
        delegate: PathRow {
            width: rail.rowWidth
            work: area.browser.workspace; committed: true
            chosen: index===area.browser.file
            onClicked: files.choose(index)
        }
    }
    Rail { id: rail; view: files }
    Label {
        visible: !area.browser.busy && !area.browser.error && !files.count
        anchors.centerIn: parent; text: area.browser.boundary ? "Parent history unavailable" : "No file changes"; color: "#a4adb8"
    }
}

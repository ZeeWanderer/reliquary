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
        id: heading
        x: 13; height: 35
        text: "■   CHANGED FILES"
        font.pixelSize: 11; font.weight: Font.Black; font.letterSpacing: 1; color: "#ffb652"
    }
    Meter {
        anchors.left: heading.right; anchors.leftMargin: 8
        anchors.verticalCenter: heading.verticalCenter
        text: String(area.browser.files.length)
    }
    ListView {
        id: files
        objectName: "changes"
        anchors.fill: parent; anchors.topMargin: 35
        clip: true; model: area.browser.files
        currentIndex: Actions.fileIndex(area.browser)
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
            chosen: index===files.currentIndex
            onClicked: files.choose(index)
        }
    }
    Rail { id: rail; view: files }
    Label {
        visible: !area.browser.busy && !area.browser.error && !files.count
        anchors.centerIn: parent; text: area.browser.boundary ? "Parent history unavailable" : "No file changes"; color: "#a4adb8"
    }
}

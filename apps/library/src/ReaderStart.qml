pragma ComponentBehavior: Bound
import QtQuick

// The selected file determines the window type. Keep the dialog parent
// alive while DesktopInstance resolves a possible duplicate off-thread.
Window {
    id: start
    required property var instance
    title: "Library Reader"
    visible: true
    width: 360
    height: 96
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "#252526"
    Text {
        anchors.centerIn: parent
        color: "#eee4d0"
        text: picker.selectedFile.toString() ? "Opening…" : "Choose a book or document"
    }
    ReaderPicker {
        id: picker
        onAccepted: start.instance.claimUrl(selectedFile)
        onRejected: start.close()
    }
    Component.onCompleted: Qt.callLater(() => picker.open())
}

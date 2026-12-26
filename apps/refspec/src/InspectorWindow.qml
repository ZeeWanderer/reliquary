pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "Actions.js" as Actions
import QtQuick.Dialogs
import QtQuick.Controls.Basic as Controls
import Reliquary.Desktop

RefspecWindow {
    id: window
    objectName: "snapshotWindow"
    required property var browser
    required property bool working
    property bool files: false
    property string initialFile: ""
    readonly property var commit: browser.commit
    function saveRevision(id,path) {
        saveFile.path=path
        saveFile.open()
    }
    FileDialog {
        id: saveFile
        property string path
        fileMode: FileDialog.SaveFile
        onAccepted: window.browser.saveRevision(window.work.root,window.commit.id,path,selectedFile,false)
    }
    Revision {
        id: tree; host: window; browser: window.browser; detached: true
        initialFile: window.initialFile
        onClosed: if (window.files) window.close()
    }
    property bool diffPrompt: false
    readonly property bool popup: menuVisible || referenceVisible || diffPrompt
    readonly property var work: browser.workspace
    readonly property string shortId: browser.commit.id.slice(0,10)
    title: shortId+" — Refspec"
    minimumWidth: 748; minimumHeight: 449
    titleContent: Legend { anchors.verticalCenter: parent.verticalCenter; text: window.working ? "Working tree" : "Commit" }
    Component.onCompleted: placement.open(window,"",WindowFit.opening(window,1140,720))
    onVisibleChanged: if (visible && files) Qt.callLater(()=>tree.open())
    onClosing: Qt.callLater(()=>window.destroy())
    Item {
        anchors.fill: parent; anchors.margins: window.rim; anchors.topMargin: window.headerHeight
        Panel {
            id: list
            width: Math.round(parent.width*0.28); height: parent.height
            titleBar: RowLayout {
                anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 6
                Legend { text: window.shortId }
                Item { Layout.fillWidth: true }
                Key { text: "Files"; onClicked: tree.open() }
            }
            ColumnLayout {
                anchors.fill: parent; spacing: 0
                Editor {
                    Layout.fillWidth: true; Layout.preferredHeight: Math.min(180,list.height*0.33)
                    readOnly: true
                    text: window.browser.commit.subject+"\n"+window.browser.commit.author+"   "+window.browser.commit.date+
                          "\n\n"+(window.working ? "Tracked files compared with "+window.shortId : window.browser.message)
                }
                Item {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    ListView {
                        id: paths
                        anchors.fill: parent; clip: true; model: window.browser.files
                        currentIndex: Actions.fileIndex(window.browser)
                        delegate: Controls.AbstractButton {
                            required property var modelData
                            required property int index
                            width: rail.rowWidth; height: 33
                            contentItem: Label {
                                leftPadding: 9; text: parent.modelData.status+"   "+parent.modelData.path
                                elide: Text.ElideMiddle
                            }
                            background: Rectangle { color: parent.index===paths.currentIndex ? "#493824" : parent.hovered ? "#2e363e" : "#181d21" }
                            onClicked: window.browser.compare(index)
                        }
                    }
                    Rail { id: rail; view: paths }
                }
            }
        }
        DiffPane {
            id: diff
            anchors { left: list.right; leftMargin: 4; right: parent.right; top: parent.top; bottom: parent.bottom }
            source: window.browser; work: window.work; workingComparison: window.working
            title: source.files[source.file]?.path || ""
            leftName: window.working ? window.shortId : source.commit.parents?.[source.parentIndex]?.slice(0,10) || "Empty tree"
            rightName: window.working ? "Working tree" : window.shortId
            onStepFile: by=>{ const n=source.files.length; if (n) source.compare((paths.currentIndex+by+n)%n) }
            Label {
                visible: !diff.title && !window.browser.busy
                anchors.centerIn: parent; text: window.browser.error || "No changes"
            }
        }
    }
}

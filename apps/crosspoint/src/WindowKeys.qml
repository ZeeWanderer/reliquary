pragma ComponentBehavior: Bound
import QtQuick

Repeater {
    id: keys
    property string closeTarget: "editor"
    readonly property string closeLabel: closeTarget === "review" ? "Review unsaved changes"
        : closeTarget === "save" ? "Close after saving"
        : closeTarget === "tray" ? "Close to tray"
        : closeTarget === "quit" ? "Close and quit" : "Close"
    signal minimize()
    signal maximize()
    model: ["−", "□", "×"]
    Cap {
        required property int index
        required property string modelData
        objectName: ["windowMinimize", "windowMaximize", "windowClose"][index]
        width: 34
        height: 39
        size: index === 1 ? 15 : 19
        symbol: modelData
        Accessible.name: ["Minimize", Window.window.visibility === Window.FullScreen || Window.window.visibility === Window.Maximized ? "Restore" : "Maximize", keys.closeLabel][index]
        hint: Accessible.name + (index === 1 ? " · F11 toggles fullscreen"
            : index !== 2 ? "" : keys.closeTarget === "tray" ? " · Ctrl+W · Ctrl+Q quits" : " · Ctrl+W")
        ink: index === 2 ? "#ffb08d" : "#edece5"
        property bool expectedTray: false
        onPressed: expectedTray = index === 2 && keys.closeTarget === "tray"
        onCanceled: expectedTray = false
        onClicked: {
            // The tray host can disappear between press and release.
            const changed = expectedTray && keys.closeTarget === "quit";
            expectedTray = false;
            if (changed) return;
            if (index === 0)
                keys.minimize();
            else if (index === 1)
                keys.maximize();
            else
                Window.window.close();
        }
    }
}

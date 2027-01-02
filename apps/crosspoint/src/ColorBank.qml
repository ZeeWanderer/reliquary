pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

Item {
    id: bank
    required property Session session
    required property string hex
    required property var counts
    required property var used
    required property bool keyboard
    required property bool frame
    required property Item boundary
    property bool showingSaved: false
    readonly property bool saved: showingSaved || !keyboard
    property string dragging: ""
    signal chosen(string value)
    signal removeSwatch(string value)
    signal failed(string message)

    FinishPreview { id: checks }

    component Swatch: Cap {
        id: swatch
        required property string modelData
        required property int index
        property int count: 0
        width: 36
        height: 38
        ivory: false
        plastic: modelData
        latched: bank.hex === modelData
        ink: checks.contrast("#10151a", plastic, "black") > checks.contrast("white", plastic, "black")
            ? "#10151a" : "#ffffff"
        text: count ? String(count) : latched ? "✓" : ""
        Accessible.name: hint
        hint: "Use " + modelData.toUpperCase()
        Rectangle {
            parent: swatch.contentItem
            anchors.fill: parent
            radius: 3
            visible: swatch.latched
            color: "transparent"
            border.color: swatch.ink
        }
    }
    Choice {
        objectName: "mixerPalette"
        width: 111
        height: 38
        labels: Object.keys(bank.session.palettes)
        current: labels.indexOf(bank.session.host.paletteName)
        hint: bank.session.paletteBlock || "Choose a preset palette across profiles."
        enabled: !bank.session.paletteBlock
        onChosen: index => {
            bank.session.host.paletteName = labels[index];
            if (bank.session.host.paletteName !== labels[index])
                bank.failed("Couldn’t save the preset palette.");
        }
    }
    Row {
        x: 120
        spacing: 4
        Repeater {
            model: bank.session.palette.concat(["#000000"])
            Swatch {
                objectName: "mixPreset_" + index
                onClicked: bank.chosen(modelData)
            }
        }
    }
    Cap {
        objectName: "mixerUsed"
        visible: bank.keyboard
        y: 45
        width: 111
        height: 38
        latched: !bank.saved
        text: (bank.frame ? "Frame" : "Used") + " · " + bank.used.length
        hint: bank.frame ? "Sample colors used in this frame." : "Sample colors used on keys and in effects."
        onClicked: bank.showingSaved = false
    }
    Cap {
        objectName: "mixerSaved"
        visible: bank.keyboard
        y: 86
        width: 111
        height: 38
        latched: bank.saved
        text: "Saved · " + bank.session.host.swatches.length
        hint: "Show colors saved across profiles."
        onClicked: bank.showingSaved = true
    }
    Ink {
        visible: !bank.keyboard
        y: 45
        width: 111
        height: 38
        stamp: true
        text: "Saved · " + bank.session.host.swatches.length
    }
    GridView {
        id: grid
        objectName: "mixerSwatches"
        x: 120
        y: 45
        width: bank.width - x
        height: 82
        cellHeight: 41
        cellWidth: Math.floor((width - scroll.gutter) / 8)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: bank.saved ? bank.session.host.swatches : bank.used
        activeFocusOnTab: count > 0
        keyNavigationEnabled: true
        highlightMoveDuration: 0
        onModelChanged: {
            currentIndex = count ? 0 : -1;
            scroll.resetPosition();
        }
        function choose() {
            if (currentIndex >= 0 && currentIndex < count)
                bank.chosen(model[currentIndex]);
        }
        Keys.onReturnPressed: choose()
        Keys.onEnterPressed: choose()
        Keys.onSpacePressed: choose()
        Keys.onPressed: event => {
            if (count && (event.key === Qt.Key_Home || event.key === Qt.Key_End)) {
                currentIndex = event.key === Qt.Key_Home ? 0 : count - 1;
                event.accepted = true;
            } else if (event.key === Qt.Key_Delete && bank.saved && currentIndex >= 0 && currentIndex < count && !bank.dragging) {
                if (!event.isAutoRepeat) bank.removeSwatch(model[currentIndex]);
                event.accepted = true;
            }
        }
        delegate: Swatch {
            id: chip
            objectName: (bank.saved ? "savedColor_" : "usedColor_") + modelData.slice(1)
            focusPolicy: Qt.NoFocus
            width: grid.cellWidth - 4
            height: grid.cellHeight - 4
            count: bank.saved ? 0 : (bank.counts[modelData] ?? 0)
            hint: modelData.toUpperCase() + (bank.saved ? " · Delete or drag outside to remove."
                : count ? " · " + count + (count === 1 ? " key" : " keys") : " · Effect color")
            onClicked: {
                grid.currentIndex = index;
                grid.forceActiveFocus(Qt.MouseFocusReason);
                bank.chosen(modelData);
            }
            Rectangle {
                anchors.fill: parent
                visible: chip.GridView.isCurrentItem && grid.activeFocus
                color: "transparent"
                radius: 5
                border.color: "#94eed8"
            }
            DragHandler {
                target: null
                enabled: bank.saved && bank.session.host.settingsReady && bank.boundary.visible
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                cursorShape: Qt.ClosedHandCursor
                onGrabChanged: (transition, point) => {
                    if (transition === PointerDevice.GrabExclusive) {
                        bank.dragging = chip.modelData;
                    } else if (transition === PointerDevice.UngrabExclusive) {
                        const value = bank.dragging;
                        bank.dragging = "";
                        if (value === chip.modelData && enabled && point.state === EventPoint.Released
                                && !bank.boundary.contains(bank.boundary.mapFromItem(null, point.scenePosition)))
                            bank.removeSwatch(value);
                    } else if (transition === PointerDevice.CancelGrabExclusive) {
                        bank.dragging = "";
                    }
                }
            }
        }
    }
    ListScroll { id: scroll; view: grid }
    Ink {
        x: grid.x
        y: grid.y
        height: grid.height
        width: grid.width
        visible: grid.count === 0
        text: bank.saved ? "Save a swatch to reuse it across profiles." : "No colors in use."
        font.pixelSize: 14
    }
}

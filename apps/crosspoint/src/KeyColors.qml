pragma ComponentBehavior: Bound
import QtQuick

Well {
    id: panel
    required property Session session
    property bool byColor: false
    property PaintKey hoveredRow: null
    readonly property int backgroundMarks: session.settingMarks(session.backgroundField)
    readonly property var preview: {
        if (!visible || !byColor) return null;
        const row = rows.activeFocus ? rows.focusedKey : hoveredRow?.hovered ? hoveredRow : null;
        return row?.codes ?? null;
    }
    radius: 8

    Row {
        x: 6
        y: 6
        width: parent.width - 12
        spacing: 5
        NavigationKey {
            objectName: "paintGroups"
            marks: panel.backgroundMarks | (panel.session.groups.some((_, i) => panel.session.marks("groups/g:" + i) & 2) ? 2 : 0)
            width: Math.floor((parent.width - parent.spacing) / 2)
            height: 30
            size: 13
            text: "Groups"
            latched: !panel.byColor
            hint: "Set the background or a named group. Individual colors in this profile take priority."
            onClicked: panel.byColor = false
        }
        NavigationKey {
            objectName: "paintByColor"
            marks: panel.session.lamps.some(k => panel.session.marks("groups/k:" + k.code) & 2) ? 2 : 0
            customHint: marks & 2 ? "individual key colors in this profile" : "no individual key edits"
            width: Math.floor((parent.width - parent.spacing) / 2)
            height: 30
            size: 13
            text: "By color"
            latched: panel.byColor
            hint: "Find keys by their design color. Select a row to change those keys together."
            onClicked: panel.byColor = true
        }
    }
    ListScroll { id: scroll; view: rows }
    ListView {
        id: rows
        objectName: "paintTargets"
        anchors.fill: parent
        anchors.margins: 6
        anchors.topMargin: 42
        clip: true
        spacing: 3
        model: panel.byColor ? (panel.visible ? panel.session.colorsByKey() : []) : ["Background", ...panel.session.groups]
        onModelChanged: {
            panel.hoveredRow = null;
            currentIndex = 0;
            scroll.resetPosition();
        }
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        Keys.onEscapePressed: {
            panel.hoveredRow = null;
            focus = false;
        }
        readonly property PaintKey focusedKey: currentItem as PaintKey
        Keys.onReturnPressed: focusedKey?.choose()
        Keys.onEnterPressed: focusedKey?.choose()
        Keys.onSpacePressed: focusedKey?.choose()
        delegate: PaintKey {}
        component PaintKey: NavigationKey {
            id: row
            required property int index
            required property var modelData
            readonly property bool colorRow: typeof modelData !== "string"
            readonly property int group: index - 1
            readonly property var codes: colorRow ? modelData.keys : []
            readonly property bool active: colorRow
                ? codes.length === panel.session.selection.length && codes.every(code => panel.session.selection.includes(code))
                : !panel.session.key && panel.session.group === group
            readonly property string hex: colorRow ? modelData.hex : panel.session.groupColor(group)
            readonly property color hue: hex
            readonly property string countLabel: codes.length + (codes.length === 1 ? " key" : " keys")
            width: rows.width - scroll.gutter
            height: Math.min(52, Math.max(30, Math.floor((rows.height - 3 * (rows.count - 1)) / Math.max(rows.count, 1))))
            latched: active
            ivory: false
            focusPolicy: Qt.NoFocus
            plastic: active ? Qt.tint("#222931", Qt.alpha(hue, .2)) : "#343d46"
            hint: colorRow ? "Select " + countLabel + " using " + hex.toUpperCase() + ". Then choose a new color."
                : group < 0 ? "Set the background for every key without a custom key or group color."
                : modelData + " · " + panel.session.source("g:" + group) + " · Select to color the whole group."
            function choose() {
                if (colorRow)
                    panel.session.selectKeys(codes.slice());
                else
                    panel.session.pick(group);
            }
            onClicked: {
                rows.focus = false;
                rows.currentIndex = index;
                choose();
            }
            onHoveredChanged: {
                if (hovered && colorRow) panel.hoveredRow = row;
                else if (panel.hoveredRow === row) panel.hoveredRow = null;
            }
            objectName: colorRow ? "keyColor_" + hex.slice(1) : "group_" + group
            marks: colorRow ? (codes.some(code => panel.session.marks("groups/k:" + code) & 2) ? 2 : 0)
                : group < 0 ? panel.backgroundMarks : panel.session.marks("groups/g:" + group)
            customHint: !colorRow ? "" : marks & 2 ? "includes individual edits" : "no individual key edits"
            text: colorRow ? hex.toUpperCase() + " · " + countLabel : modelData
            contentItem: Item {
                Rectangle {
                    x: 9
                    width: Math.min(parent.height - 2, 25)
                    height: width
                    radius: 4
                    anchors.verticalCenter: parent.verticalCenter
                    color: "#0b0f11"
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 2
                        radius: 3
                        color: row.hue
                        Rectangle {
                            x: 1
                            y: 1
                            width: parent.width - 2
                            height: 3
                            color: "#33ffffff"
                            radius: 1
                        }
                    }
                }
                Ink {
                    anchors.fill: parent
                    leftPadding: 42
                    rightPadding: 17
                    text: row.text
                    color: row.active ? "#ffffff" : "#dbe0df"
                    font.pixelSize: row.colorRow ? 13 : 14
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: 6
                border.width: 2
                border.color: "#ffc079"
                color: "transparent"
                visible: rows.activeFocus && row.ListView.isCurrentItem
            }
        }
    }
}

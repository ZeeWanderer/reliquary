pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

Flow {
    id: links
    readonly property var paperFinish: Window.window?.paperFinish ?? Materials.builtin("classic").paper
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    required property var drawer
    required property var sites
    readonly property bool compact: width < 365
    spacing: compact ? 5 : 8

    // Even a long release list needs only one address menu.
    PaperMenu {
        id: options; width: 184; contextMenu: true
        property string address
        function showAt(url, point) {
            address = url
            popup(point)
        }
        PaperItem { text: "Open link"; symbol: "open"; onTriggered: links.drawer.openLink(options.address) }
        PaperItem { text: "Copy address"; symbol: "copy"; onTriggered: links.drawer.copy(options.address) }
    }

    Repeater {
        model: links.sites
        delegate: AbstractButton {
            id: site
            required property var modelData
            required property int index
            readonly property bool builtIn: !!modelData.provider
            readonly property bool hot: hovered || down || visualFocus
            text: modelData.name + (modelData.detail ? " · " + modelData.detail : "")
            Accessible.name: text
            hoverEnabled: true
            width: Math.min(links.width,implicitContentWidth + (builtIn && !links.compact ? 2 : 0))
            height: builtIn ? 33 : 30
            onClicked: links.drawer.openLink(modelData.url)
            Keys.onMenuPressed: options.showAt(modelData.url,site.mapToItem(links,0,height))
            CardHint {
                offered: site.hovered && !site.down && !options.visible
                text: site.text + "  ·  " + site.modelData.host
            }
            MouseArea {
                anchors.fill: parent; acceptedButtons: Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: mouse => options.showAt(site.modelData.url,site.mapToItem(links,mouse.x,mouse.y))
            }
            background: Rectangle {
                color: site.down ? "#20462d10" : site.hot ? "#13235b52" : "transparent"
                radius: 3
                border.color: site.visualFocus ? "#805c35" : "transparent"
            }
            contentItem: Loader { sourceComponent: site.builtIn ? provider : ordinary }
            Component {
                id: provider
                Row {
                    spacing: links.compact ? 3 : 4
                    ProviderStamp {
                        id: stamp
                        provider: site.modelData.provider
                        season: site.modelData.season || 0
                        emphasized: site.hot
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Ink {
                        visible: !!text
                        text: stamp.season ? "" : site.modelData.detail
                        width: Math.min(implicitWidth,Math.max(24,links.width - stamp.width - 24))
                        anchors.verticalCenter: parent.verticalCenter
                        font.pixelSize: 14; font.bold: true; font.underline: site.hot
                        color: stamp.ink
                    }
                    InkMark { symbol: "arrow"; width: 10; ink: stamp.ink; anchors.verticalCenter: parent.verticalCenter }
                }
            }
            Component {
                id: ordinary
                Item {
                    implicitWidth: words.implicitWidth + 29
                    readonly property color ink: [links.printingFinish.alert,links.printingFinish.linkGreen,links.printingFinish.linkBlue][site.index%3]
                    Rectangle {
                        id: outline
                        width: parent.width; height: 25; radius: 3
                        anchors.verticalCenter: parent.verticalCenter
                        rotation: [-1.25,0.78,-0.68,0.94][site.index%4]
                        color: "transparent"
                        border.width: 1.4; border.color: parent.ink
                        opacity: site.hot ? 1 : 0.9
                        Rectangle { x: 4; y: 3; width: parent.width-8; height: 1; color: parent.border.color; opacity: 0.53 }
                        Rectangle { x: 4; y: parent.height-4; width: parent.width-8; height: 1; color: parent.border.color; opacity: 0.53 }
                        Ink {
                            id: words; text: site.text; x: 7
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(0,parent.width-29)
                            font.bold: true; font.pixelSize: links.compact ? 11 : 12
                            caps: true; font.letterSpacing: links.compact ? 0.15 : 0.48
                            color: outline.border.color
                        }
                        InkMark {
                            symbol: "arrow"; ink: outline.border.color; width: 12
                            anchors.right: parent.right; anchors.rightMargin: 7
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Image { anchors.fill: parent; opacity: links.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                    }
                }
            }
        }
    }
}

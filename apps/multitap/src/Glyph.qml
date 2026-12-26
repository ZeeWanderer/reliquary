pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: glyph
    property string symbol
    property color ink: "#ececf3"
    implicitWidth: 20
    implicitHeight: 20
    readonly property var paths: ({
        pad: "M9 6 H15 C20 4 21 7 22 17 C22 21 18 19 16 16 H8 C6 19 2 21 2 17 C3 7 4 4 9 6 Z M6 11 H10 M8 9 V13 M15 12 h0.3 M17 10 h0.3",
        keyboard: "M2 5 H22 V19 H2 Z M5 9 h.2 M8.5 9 h.2 M12 9 h.2 M15.5 9 h.2 M19 9 h.2 M5 12 h.2 M8.5 12 h.2 M12 12 h.2 M15.5 12 h.2 M19 12 h.2 M8 15 H16",
        mouse: "M5 9 A7 7 0 0 1 19 9 V15 A7 7 0 0 1 5 15 Z M12 3 V9 M5 10 H19",
        eye: "M2 12 Q12 -3 22 12 Q12 27 2 12 Z M9 12 A3 3 0 1 0 15 12 A3 3 0 1 0 9 12",
        wait: "M3 12 A9 9 0 1 0 21 12 A9 9 0 1 0 3 12 M12 6 V12 L16 14",
        plus: "M5 12 H19 M12 5 V19", close: "M5 5 L19 19 M19 5 L5 19",
        retry: "M4 4 V10 H10 M4 10 A8 8 0 1 1 6 18",
        check: "M5 12 L10 17 L20 7",
        down: "M6 9 L12 15 L18 9", minimize: "M5 16 H19",
        search: "M3 10 A7 7 0 1 0 17 10 A7 7 0 1 0 3 10 M15 15 L21 21",
        settings: "M9.5 2h5l.7 2.8 2 .95 2.85-.8 2.2 4-2.1 2V13l2.1 2-2.2 4-2.85-.8-2 .96-.7 2.84h-5l-.7-2.84-2-.96-2.85.8-2.2-4 2.1-2v-2.05l-2.1-2 2.2-4 2.85.8 2-.95Z M8.55 12a3.45 3.45 0 1 0 6.9 0a3.45 3.45 0 1 0-6.9 0",
        panel: "M2 4 H22 V20 H2 Z M2 9 H22",
        power: "M12 2 V11 M7 5 A9 9 0 1 0 17 5",
        link: "M9 15 L15 9 M9 10 L6 13 A4 4 0 1 0 11 18 L14 15 M10 9 L13 6 A4 4 0 1 1 18 11 L15 14",
        star: "M12 2 L15 9 L22 9 L16 14 L18 21 L12 17 L6 21 L8 14 L2 9 L9 9 Z"
    })
    // A cached SVG image is a normal clipped scene-graph node on both the
    // accelerated and software renderers. Rasterize at the target density.
    Image {
        anchors.centerIn: parent
        width: Math.min(glyph.width,glyph.height); height: width
        readonly property int pixels: Math.max(1, Math.ceil(width * Screen.devicePixelRatio))
        sourceSize: Qt.size(pixels,pixels)
        source: !glyph.paths[glyph.symbol] ? "" : "data:image/svg+xml," + encodeURIComponent(
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">' +
            '<path stroke="' + glyph.ink + '" fill="' + (glyph.symbol==="star"?glyph.ink:"none") +
            '" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round" d="' +
            glyph.paths[glyph.symbol] + '"/></svg>')
    }
}

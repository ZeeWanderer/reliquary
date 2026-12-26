import QtQuick
import "Materials.js" as Materials

Image {
    id: pen
    required property string symbol
    property color ink: (Window.window?.printingFinish ?? Materials.builtin("classic").printing).symbol
    width: 21; height: width
    sourceSize: Qt.size(width*2,height*2)
    smooth: true
    function path(key) {
        switch (key) {
        case "pencil": return "M3.7 20.4L5 14.8L16.9 2.9Q18.4 1.7 20.7 4.6Q21.9 5.9 20.8 7.1L9 19.1Z M5.1 14.9L8.9 18.9 M14.4 5.6L18.4 9.6 M7.2 16.8L15.9 8 M4.4 18L6.1 19.7"
        case "advance":
        case "watched":
            return "M16 2.9C7.4 -0.3 0.4 7.1 2.7 15C4.4 21.1 11.3 23.3 17.2 20.1C23.5 16.7 22.3 5.2 13.6 2.9 " +
                   (key === "watched" ? "M6.7 12.4L10.6 16L17.6 7.9" : "M7.6 12.1L16.6 11.7 M12.1 7.5L12 16.6")
        case "back": return "M15.5 2.8C7.4 0.1 0.3 7.5 2.7 15.4C4.6 21.8 12.1 23.1 17.3 19.9C23.7 16.1 22.3 5 13.6 2.9 M7.5 12.1L16.6 11.7"
        case "status": return "M10.2 11C10.3 8.9 8.3 7.8 8.4 5.8C8.6 1.1 15.8 1.4 15.5 6C15.4 8.5 13.7 8.9 13.8 11L18 11.5Q20.4 11.9 20.4 14.9L20.3 17L3.7 16.9L3.7 14.6Q3.8 11.5 6.2 11.4Z M5.5 20.4L18.6 20.2"
        case "copy": return "M9.3 6.5L20.2 6.9L19.9 21L8.9 20.6Z M6 16.6L3.3 16.8L3.8 2.7L15.1 2.9L15 4 M12.3 11L17.1 11 M12.2 14.5L16.4 14.5"
        case "open": return "M12.1 5.9L5.5 5.8Q3.1 5.6 3.4 8.3L3.6 18.2Q3.5 20.8 5.5 20.6L16.4 20.4Q18.5 20.4 18.3 18.7L18.3 12.6 M10 14L20.9 3.3 M13.7 3.4L20.8 3.1L20.6 10.2"
        case "chain": return "M10.7 7L13.4 4.2A4.7 4.7 0 0 1 20 10.9L16.6 14.3Q13.7 17.2 10.3 14.8 M13.5 17.3L10.8 20A4.8 4.8 0 0 1 4 13.4L7.5 9.9Q10.5 6.9 13.7 9.1"
        case "arrow": return "M4.5 19.6Q11.5 11.5 19.4 4.4 M7.5 4.8L19.6 4.2L19.1 15.6"
        case "chevron": return "M8.5 4.2L16.6 12.1L8.5 19.7"
        case "archive": return "M2.8 4.4L21.2 4.1L21.1 8.6L3 8.8Z M4.5 8.9L4.9 20.2L19.4 20L19.7 8.8 M9.3 12.6L14.5 12.6"
        case "refresh": return "M20 10A8.2 8.2 0 0 0 5 7.2L3.4 9.8 M3.3 4.1L3.2 10L8.6 10 M4 14A8.2 8.2 0 0 0 19 16.7L20.5 14.2 M20.6 19.8L20.6 14L15.2 14.2"
        case "check": return "M3.6 12L9.4 18L20.1 5.7"
        case "title": return "M4.2 8.6L4 4.5L20 4.3L20 8.2 M12.1 4.4L11.8 19.8 M8.5 19.9L15.6 19.9"
        case "book": return "M3 4.8Q8.3 3.5 12 6.2Q16 3.5 21 4.8L21 18Q15.3 17.2 12 20.1Q8.3 17.2 3 18Z M12 6.3L12 20"
        case "restore": return "M9.5 3L3 9L9.3 14.4 M3.6 9.1L14.4 9Q23 9.6 20.1 17.3Q18.8 20.7 12.2 20.3"
        default: return ""
        }
    }
    readonly property string stroke: path(symbol)
    source: !stroke ? "" : "data:image/svg+xml;utf8,"+encodeURIComponent(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path stroke="'+pen.ink+'" fill="none" stroke-width="'+(width<16?2.2:1.85)+'" stroke-linecap="round" stroke-linejoin="round" d="'+stroke+'"/></svg>')
}

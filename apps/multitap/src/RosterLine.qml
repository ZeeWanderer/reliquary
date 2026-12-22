import QtQuick

// A fallback font can have a line box much taller than its visible glyphs.
// Keep the slot fixed and let Qt shape each script inside it.
Legend {
    height: 22
    horizontalAlignment: Text.AlignLeft
    verticalAlignment: Text.AlignVCenter
    maximumLineCount: 1
    elide: Text.ElideRight
    clip: true
}

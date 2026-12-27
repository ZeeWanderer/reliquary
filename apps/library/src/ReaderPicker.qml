import QtQuick.Dialogs

FileDialog {
    objectName: "readerFilePicker"
    title: "Open book"
    nameFilters: ["Books (*.epub *.fb2 *.mobi *.prc *.cbz *.pdf *.EPUB *.FB2 *.MOBI *.PRC *.CBZ *.PDF)"]
}

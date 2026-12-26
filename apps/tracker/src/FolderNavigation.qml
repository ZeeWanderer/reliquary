pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

RowLayout {
    id: navigation
    required property var book
    readonly property int at: book.ids.indexOf(book.member)
    readonly property string previous: neighbor(-1)
    readonly property string following: neighbor(1)
    function neighbor(step) {
        for (let i=at+step; i>=0 && i<book.size; i+=step)
            if (!book.cards[book.ids[i]]?.unavailable) return book.ids[i]
        return ""
    }
    spacing: 2
    PaperAction {
        text: "‹"; hint: "Previous card"; size: 21
        enabled: !!navigation.previous; treatment: PaperAction.Label
        onClicked: navigation.book.inspect(navigation.previous)
    }
    PaperAction {
        treatment: PaperAction.Label
        text: navigation.book.orders[navigation.book.order].name+"   "+(navigation.at+1)+"/"+navigation.book.size+"  ▾"
        Layout.maximumWidth: 135
        onClicked: choices.toggle()
        PaperMenu {
            id: choices; y: parent.height; width: 190
            Repeater {
                model: navigation.book.orders
                PaperItem {
                    required property int index
                    required property var modelData
                    text: modelData.name
                    marked: navigation.book.order===index
                    onTriggered: navigation.book.update({order:index})
                }
            }
        }
    }
    PaperAction {
        text: "›"; hint: "Next card"; size: 21
        enabled: !!navigation.following; treatment: PaperAction.Label
        onClicked: navigation.book.inspect(navigation.following)
    }
}

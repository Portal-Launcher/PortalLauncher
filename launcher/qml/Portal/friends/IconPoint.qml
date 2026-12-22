import QtQuick
import Portal

// One thing to know before saying yes: an icon, what it is, and a line about it. The icon stands on the page,
// not on a plate, so it does not look like something to press.
Item {
    id: point

    property string iconName: ""
    property string title: ""
    property string text: ""

    width: parent ? parent.width : 0
    height: words.height

    Accessible.role: Accessible.StaticText
    Accessible.name: title + ". " + text

    Icon {
        y: 1
        name: point.iconName
        size: 22
        color: Theme.accentText
    }
    Column {
        id: words
        x: 40
        width: parent.width - 40
        spacing: 3

        Label {
            width: parent.width
            text: point.title
            role: "title"
        }
        Label {
            width: parent.width
            text: point.text
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }
}

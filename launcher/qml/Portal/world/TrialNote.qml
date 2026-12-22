import QtQuick
import Portal

// One thing a trial found out, or asks for: what it is, and what that means. What kind it is stands over the group in words.
Item {
    id: note

    // One that asks for something has its title in the colour for it.
    property bool urgent: false
    property string title: ""
    property string detail: ""

    width: parent ? parent.width : 0
    height: words.height
    Accessible.role: Accessible.StaticText
    Accessible.name: title + ". " + detail

    Column {
        id: words
        width: parent.width
        spacing: 2

        Label {
            width: parent.width
            text: note.title
            role: "strong"
            color: note.urgent ? Theme.warning : Theme.text
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Label {
            visible: note.detail.length > 0
            width: parent.width
            text: note.detail
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }
}

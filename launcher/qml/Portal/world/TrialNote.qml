import QtQuick
import Portal

// One thing a trial found out: a mark for what kind it is, what it is, and what that means.
Item {
    id: note

    // good, loss, note, unknown
    property string tone: "note"
    property string title: ""
    property string detail: ""

    width: parent ? parent.width : 0
    height: words.height
    Accessible.role: Accessible.StaticText
    Accessible.name: title + ". " + detail

    Icon {
        y: 1
        name: note.tone === "good" ? "check" : note.tone === "loss" ? "circle-minus" : note.tone === "unknown" ? "circle-help" : "info"
        size: 16
        color: note.tone === "good" ? Theme.positive : note.tone === "loss" ? Theme.warning : Theme.textDim
    }
    Column {
        id: words
        x: 28
        width: parent.width - 28
        spacing: 2

        Label {
            width: parent.width
            text: note.title
            role: "strong"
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

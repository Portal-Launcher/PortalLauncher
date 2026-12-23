import QtQuick
import Portal
import Portal.Backend

// Your line, being written: 160 characters on one line, saved when you leave the field or press Enter.
Item {
    id: writer

    property var page: null

    readonly property string saved: (page && page.mine.profile && page.mine.profile.words) || ""
    readonly property bool muted: page !== null && page.mine.muted === true

    function take() {
        field.forceActiveFocus(Qt.TabFocusReason)
    }
    function save() {
        const next = field.text.replace(/\s+/g, " ").trim()
        if (next !== saved)
            People.change({ words: next })
    }

    implicitHeight: 64
    Component.onDestruction: save()

    Row {
        y: 10
        width: parent.width
        spacing: 4

        TextField {
            id: field
            objectName: "personWords"
            width: parent.width - chip.width - 4
            text: writer.saved
            maximumLength: 160
            enabled: !writer.muted
            placeholderText: writer.muted ? qsTr("You can't change your line right now") : qsTr("One line about you")
            Accessible.name: qsTr("One line about you")
            onAccepted: writer.save()
            onActiveFocusChanged: if (!activeFocus) writer.save()
        }
        AudienceChip {
            id: chip
            objectName: "audience-words"
            anchors.verticalCenter: field.verticalCenter
            about: qsTr("your line")
            audience: writer.page ? (writer.page.who.words || "friends") : "friends"
            onPicked: audience => writer.page.choose("words", audience)
            onAskEveryone: writer.page.askEveryone(["words"], about)
        }
    }
    Label {
        y: 48
        text: field.text.length > 120 ? qsTr("%1 characters left").arg(160 - field.text.length) : ""
        role: "small"
        color: Theme.textDim
    }
}

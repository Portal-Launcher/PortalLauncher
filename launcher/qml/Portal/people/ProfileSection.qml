import QtQuick
import Portal

// One part of a profile: its name, what goes beside the name, and what it says. On your own page the audience of the
// part stands at the right end.
Column {
    id: section

    property string title
    property string note: ""
    property string part: ""           // the part of a profile this is, for its audience
    property var page: null            // the ProfilePage, for your own
    property string about: ""
    property bool empty: false         // nothing in it yet, on your own page: one line, and no room for what is not there
    default property alias body: content.data

    readonly property bool mine: page !== null && page.editing && part.length > 0

    width: parent ? parent.width : 0
    spacing: 0

    Accessible.role: Accessible.Grouping
    Accessible.name: title
    Accessible.description: note

    Item {
        width: parent.width
        height: 40

        Label {
            id: heading
            anchors.verticalCenter: parent.verticalCenter
            text: section.title
            role: "title"
        }
        Label {
            anchors.left: heading.right
            anchors.leftMargin: 10
            anchors.right: chip.active ? chip.left : parent.right
            anchors.rightMargin: chip.active ? 8 : 0
            anchors.baseline: heading.baseline
            text: section.note
            role: "small"
            color: Theme.textDim
        }
        Loader {
            id: chip
            active: section.mine
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: AudienceChip {
                objectName: "audience-" + section.part
                about: section.about
                usual: section.page ? section.page.usual : ""
                audience: section.mine ? (section.page.who[section.part] || "friends") : "friends"
                onPicked: audience => section.page.choose(section.part, audience)
                onAskEveryone: section.page.askEveryone([section.part], section.about)
            }
        }
    }
    Item { width: 1; height: 8; visible: section.empty }
    Column {
        id: content
        visible: !section.empty
        width: parent.width
        topPadding: 12
        spacing: 0
    }
}

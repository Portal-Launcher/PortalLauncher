import QtQuick
import Portal
import Portal.Backend

// One thing about playing together that wants an answer or shows how far it
// is: a friend at the door, the way into a friend's world, an invite, your own
// world. A face or an icon, a line, a second line, and what can be done.
Rectangle {
    id: card

    property string who: ""           // whose face; empty shows the icon
    property string uuid: ""
    property string iconName: "users"
    property string title
    property string detail: ""
    property string tone: "plain"     // "plain", "accent" or "danger"
    property bool busy: false
    default property alias actions: actionRow.data
    property alias extra: extraSlot.data

    readonly property color ink: tone === "danger" ? Theme.danger : Theme.accent

    width: parent ? parent.width : 320
    height: body.height + 28
    radius: Theme.radiusLg
    color: tone === "plain" ? Theme.surface : Theme.alpha(ink, Theme.dark ? 0.09 : 0.06)
    border.width: 1
    border.color: tone === "plain" ? Theme.line : Theme.alpha(ink, 0.32)

    Accessible.role: Accessible.Grouping
    Accessible.name: title
    Accessible.description: detail

    Column {
        id: body
        x: 14
        y: 14
        width: parent.width - 28
        spacing: 0

        Item {
            width: parent.width
            height: Math.max(36, words.height)

            FriendAvatar {
                visible: card.who.length > 0
                size: 36
                name: card.who
                minecraftUuid: card.uuid
                bust: card.uuid.length > 0
                ringColor: card.color
            }
            Rectangle {
                visible: card.who.length === 0
                width: 36
                height: 36
                radius: 10
                color: Theme.alpha(card.ink, 0.14)

                Icon {
                    anchors.centerIn: parent
                    name: card.iconName
                    size: 18
                    color: card.tone === "danger" ? Theme.danger : Theme.accentText
                }
            }
            Column {
                id: words
                x: 48
                width: parent.width - 48 - (spin.visible ? 26 : 0)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Label {
                    width: parent.width
                    text: card.title
                    role: "strong"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    visible: text.length > 0
                    width: parent.width
                    text: card.detail
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }
            Spinner {
                id: spin
                visible: card.busy
                running: visible
                calm: true
                size: 16
                color: Theme.textMuted
                anchors.right: parent.right
                y: 10
            }
        }

        Column {
            id: extraSlot
            // Padding instead of hiding: a slot hidden for being empty would never see its children show up.
            topPadding: visibleChildren.length > 0 ? 12 : 0
            width: parent.width
            spacing: 8
        }

        Row {
            id: actionRow
            topPadding: visibleChildren.length > 0 ? 12 : 0
            x: 48
            spacing: 8
        }
    }
}

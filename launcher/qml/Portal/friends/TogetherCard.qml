import QtQuick
import Portal
import Portal.Backend

// One thing about playing together that wants an answer or shows how far it
// is: a friend at the door, the way into a friend's world, an invite, your own
// world. A face or an icon, a line, a second line, and what can be done.
Item {
    id: card

    property string who: ""           // whose face; empty shows the icon
    property string uuid: ""
    property string iconName: "users"
    property string title
    property string detail: ""
    property string tone: "plain"     // "plain", "accent" or "danger"
    property bool busy: false
    // Over another page instead of in the Friends rail: it lifts off the page and nothing behind it shows or is clicked.
    property bool floating: false
    // Somebody is waiting on this one, so a screen reader says it when it shows up.
    property bool urgent: false
    // 1 down to 0 while the time to answer runs; below 0 shows no line.
    property real timeLeft: -1
    // A quiet x that puts the card aside; what it means is said in `dismissTip`.
    property bool dismissible: false
    property string dismissTip: ""
    signal dismissed()
    readonly property bool hovered: cardHover.hovered
    default property alias actions: actionRow.data
    property alias extra: extraSlot.data

    readonly property color ink: tone === "danger" ? Theme.danger : Theme.accent
    // What the face's ring blends into.
    readonly property color base: floating ? Theme.raised : Theme.surface

    width: parent ? parent.width : 320
    height: body.height + 28

    Accessible.role: urgent ? Accessible.AlertMessage : Accessible.Grouping
    Accessible.name: title
    Accessible.description: detail

    SoftShadow {
        visible: card.floating
        anchors.fill: panel
        offset.y: 10
        radius: panel.radius
        blur: 28
        color: Theme.alpha(Theme.obsidian, Theme.dark ? 0.5 : 0.2)
    }
    Rectangle {
        id: panel
        anchors.fill: parent
        radius: Theme.radiusLg
        color: card.base
        border.width: 1
        border.color: card.tone === "plain" ? (card.floating ? Theme.lineStrong : Theme.line) : Theme.alpha(card.ink, 0.32)

        // The tone is a wash over a solid card, never the card itself.
        Rectangle {
            visible: card.tone !== "plain"
            anchors.fill: parent
            radius: parent.radius
            color: Theme.alpha(card.ink, Theme.dark ? 0.09 : 0.06)
        }
        Rectangle {
            visible: card.timeLeft >= 0
            x: parent.radius
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 1
            width: (parent.width - 2 * parent.radius) * Math.max(0, Math.min(1, card.timeLeft))
            height: 2
            radius: 1
            color: Theme.alpha(card.ink, 0.55)

            // Glides while someone is looking; steps once a second beside a running game or behind another window.
            Behavior on width {
                enabled: !Pace.asleep && !Theme.reduceMotion
                NumberAnimation { duration: 1000 }
            }
        }
    }
    HoverHandler {
        id: cardHover
    }
    // A click or a scroll on the card stays with the card.
    MouseArea {
        anchors.fill: parent
        enabled: card.floating
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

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
                ringColor: card.base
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
                width: parent.width - 48 - (spin.visible ? 26 : 0) - (dismiss.visible ? 30 : 0)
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
            IconButton {
                id: dismiss
                objectName: "togetherCardDismiss"
                visible: card.dismissible
                anchors.right: parent.right
                anchors.rightMargin: -6
                y: -6
                extent: 28
                iconSize: 14
                iconName: "x"
                tip: card.dismissTip
                Accessible.name: card.dismissTip
                onClicked: card.dismissed()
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

        // Everything lines up under the words, not under the face.
        Column {
            id: extraSlot
            // Padding instead of hiding: a slot hidden for being empty would never see its children show up.
            topPadding: visibleChildren.length > 0 ? 12 : 0
            x: 48
            width: parent.width - 48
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

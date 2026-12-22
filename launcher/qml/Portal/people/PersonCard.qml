import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// A person, wherever one is shown: the face from their skin, the name, up to three badges, and one line under it.
// Pressing it opens their profile over the page.
//
//     PersonCard { uuid: review.author; name: review.name; badges: review.badges; line: "Reviewed 3 days ago" }
//
// `small` is the one-line form for a list of many. Set `opens` to false where the row around it is what is pressed.
Item {
    id: card

    property string uuid
    property string name
    property var badges: []            // ["early"] or [{ id, at }], as the service sends them
    property string line: ""
    property string presence: ""
    property bool small: false
    property bool opens: true
    property color ground: Theme.window

    signal opened()

    readonly property real face: small ? 24 : 38
    readonly property bool lit: opens && (hover.hovered || card.activeFocus)

    function open() {
        if (!opens || uuid.length === 0)
            return
        card.opened()
        People.open(uuid, name)
    }

    // What the words ask for, never what they were given: a caller may set the width from this.
    implicitWidth: Math.ceil(words.x + Math.max(nameWords.implicitWidth + (marks.implicitWidth > 0 ? marks.implicitWidth + 6 : 0), lineWords.visible ? lineWords.implicitWidth : 0))
    implicitHeight: small ? 32 : 46
    activeFocusOnTab: opens

    Accessible.role: opens ? Accessible.Button : Accessible.StaticText
    Accessible.name: {
        const worn = card.badges.map(b => PeopleWords.badge(b.id || b).name)
        return worn.length > 0 ? qsTr("%1, %2").arg(card.name).arg(worn.join(", ")) : card.name
    }
    Accessible.description: card.line
    Accessible.onPressAction: card.open()

    Keys.onPressed: event => {
        if (!card.opens || (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter && event.key !== Qt.Key_Space))
            return
        if (!event.isAutoRepeat)
            card.open()
        event.accepted = true
    }

    HoverHandler {
        id: hover
        enabled: card.opens
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        enabled: card.opens
        onTapped: card.open()
    }

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: -6
        anchors.rightMargin: -8
        radius: Theme.radius
        visible: card.opens
        color: hover.hovered ? Theme.hover : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }
        FocusRing {
            visible: card.activeFocus
        }
    }

    PersonFace {
        id: portrait
        anchors.verticalCenter: parent.verticalCenter
        size: card.face
        uuid: card.uuid
        name: card.name
        presence: card.presence
        ringColor: card.ground
    }

    Column {
        id: words
        x: card.face + (card.small ? 8 : 12)
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(0, card.width - x)
        spacing: 1

        Row {
            id: nameRow
            spacing: 6

            Label {
                id: nameWords
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, Math.max(20, words.width - (marks.width > 0 ? marks.width + 6 : 0)))
                text: card.name
                role: "strong"
            }
            Row {
                id: marks
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3

                Repeater {
                    model: card.badges.slice(0, 3)

                    BadgeMark {
                        required property var modelData
                        badge: modelData.id || modelData
                        size: 16
                    }
                }
            }
        }
        Label {
            id: lineWords
            visible: !card.small && card.line.length > 0
            width: parent.width
            text: card.line
            role: "small"
            color: Theme.textDim
        }
    }
}

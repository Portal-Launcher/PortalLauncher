import QtQuick
import Portal

// A few overlapping faces and a count for the rest.
// people: [{ name, avatar, minecraftUuid }]
Item {
    id: stack

    property var people: []
    property int limit: 4
    property real size: 22
    property color ringColor: Theme.surface
    // Friends whose skin is known stand as busts.
    property bool busts: false

    readonly property int total: people.length
    readonly property int shownCount: total > limit ? limit - 1 : total
    readonly property int extra: total - shownCount
    readonly property real step: size - 6

    implicitWidth: total === 0 ? 0 : shownCount * step + 6 + (extra > 0 ? bubble.width + 3 : 0)
    implicitHeight: size

    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("%Ln members", "", total)

    Repeater {
        model: stack.shownCount

        Rectangle {
            id: slot

            required property int index
            readonly property var person: stack.people[index] ?? null

            x: index * stack.step - 2
            y: -2
            z: stack.limit - index
            width: stack.size + 4
            height: stack.size + 4
            radius: Math.round(stack.size * 0.24) + 2
            color: stack.ringColor

            FriendAvatar {
                anchors.centerIn: parent
                size: stack.size
                name: slot.person ? slot.person.name : ""
                image: slot.person ? String(slot.person.avatar) : ""
                minecraftUuid: slot.person ? (slot.person.minecraftUuid || "") : ""
                bust: stack.busts
            }
        }
    }

    Rectangle {
        id: bubble
        visible: stack.extra > 0
        x: stack.shownCount * stack.step + 9
        width: Math.max(stack.size, more.implicitWidth + 10)
        height: stack.size
        radius: Math.round(stack.size * 0.24)
        color: Theme.hover

        Label {
            id: more
            anchors.centerIn: parent
            text: "+" + stack.extra
            role: "caption"
            tabular: true
            color: Theme.textMuted
        }
    }
}

import QtQuick
import Portal
import Portal.Backend
import "../friends/Social.js" as Social

// The names somebody went by: those Portal was there to see, and those this PC has met them under. Nobody can be asked
// for the rest, and the page says so instead of looking complete.
ProfileSection {
    id: section

    property var player: null
    property var said: []              // [{ name, until }] from the service
    property string current

    readonly property var all: {
        const out = []
        const have = {}
        for (const was of said) {
            have[was.name.toLowerCase()] = true
            out.push({ name: was.name, until: was.until, said: true })
        }
        for (const seen of (player && page && !page.own ? player.names : [])) {
            const key = seen.name.toLowerCase()
            if (seen.current || have[key] || key === current.toLowerCase())
                continue
            have[key] = true
            out.push({ name: seen.name, until: seen.dated ? seen.last : 0, said: false })
        }
        out.sort((a, b) => b.until - a.until)
        return (current.length > 0 ? [{ name: current, now: true }] : []).concat(out)
    }
    readonly property int count: all.length

    title: qsTr("Names")
    part: "names"
    about: qsTr("your earlier names")
    empty: count < 2
    note: empty ? qsTr("New ones join from now on") : ""

    Repeater {
        model: section.all

        Item {
            id: row
            required property var modelData
            required property int index
            width: section.width
            height: 34

            Label {
                id: word
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width * 0.55)
                text: row.modelData.name
                role: "strong"
                color: row.modelData.now ? Theme.text : Theme.textMuted
            }
            Label {
                anchors.left: word.right
                anchors.leftMargin: 12
                anchors.right: drop.visible ? drop.left : parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.now ? qsTr("Now")
                    : row.modelData.until > 0 ? (row.modelData.said ? qsTr("Until %1") : qsTr("You met them under it, %1")).arg(Social.day(row.modelData.until))
                    : qsTr("Before Portal kept dates")
                role: "small"
                color: Theme.textDim
            }
            IconButton {
                id: drop
                visible: section.mine && row.modelData.said === true
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                extent: 28
                iconSize: 14
                iconName: "x"
                tip: qsTr("Take it out for good")
                onClicked: People.change({ forgetName: row.modelData.name })
            }
        }
    }
    Label {
        width: parent.width
        topPadding: 8
        text: qsTr("Mojang stopped telling anyone a player's old names in 2022. Portal has kept each new one since it first met the player.")
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.2
    }
    Item { width: 1; height: 30 }
}

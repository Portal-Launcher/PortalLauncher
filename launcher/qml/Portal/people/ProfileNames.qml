import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// The names somebody had: those Portal saw, and those this PC has met them under. Mojang tells nobody the rest, and the
// page says so instead of looking complete.
ProfileSection {
    id: section

    property var player: null
    property bool own: false
    property var said: []              // [{ name, until }] from the service
    property string current
    property bool byMonth: false       // a stranger is told the month only

    readonly property var all: {
        const out = []
        const have = {}
        for (const was of said) {
            have[was.name.toLowerCase()] = true
            out.push({ name: was.name, until: was.until || 0, said: true })
        }
        for (const seen of (player && !own ? player.names : [])) {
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

    Repeater {
        model: section.all

        Item {
            id: row
            required property var modelData
            required property int index
            width: section.width
            height: 40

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
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.now ? qsTr("Now")
                    : row.modelData.until > 0 ? (row.modelData.said ? qsTr("Until %1") : qsTr("Seen on this PC %1")).arg(section.byMonth && row.modelData.said ? PeopleWords.month(row.modelData.until) : PeopleWords.day(row.modelData.until))
                    : qsTr("Date unknown")
                horizontalAlignment: Text.AlignRight
                color: Theme.textMuted
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    Label {
        width: parent.width
        topPadding: 8
        text: qsTr("Mojang no longer shares old names. Portal adds a name when it sees a player change it, so older ones can be missing.")
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.2
    }
}

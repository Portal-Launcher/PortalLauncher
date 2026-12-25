import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// The names somebody had: those Portal saw, and those this PC has met them under. Mojang tells nobody the rest, and the
// wardrobe says so instead of looking complete. `few` is the short list on the first page: earlier names only, the newest
// first. With `changing` each of your own can be hidden from other people and shown again.
ProfileSection {
    id: section

    property var player: null
    property bool own: false
    property var said: []              // [{ name, until }] from the service
    property string current
    property real since: 0              // when they changed to the name they have now, 0 when nobody knows
    property bool byMonth: false       // a stranger is told the month only
    property int few: 0
    property bool changing: false

    // Their profile says it all: what this PC remembers beside it may be a name they hid.
    property bool told: false
    readonly property var all: {
        const out = []
        const have = {}
        for (const was of said) {
            have[was.name.toLowerCase()] = true
            out.push({ name: was.name, since: was.since || 0, until: was.until || 0, said: true, off: was.off === true })
        }
        for (const seen of (player && !own && !told ? player.names : [])) {
            const key = seen.name.toLowerCase()
            if (seen.current || have[key] || key === current.toLowerCase())
                continue
            have[key] = true
            out.push({ name: seen.name, since: 0, until: seen.dated ? seen.last : 0, said: false })
        }
        out.sort((a, b) => b.until - a.until)
        // A service from before said only when each ended: the next one began then.
        const ends = out.filter(n => n.said && n.until > 0).map(n => n.until)
        const began = before => ends.reduce((a, end) => end < before ? Math.max(a, end) : a, 0)
        for (const one of out)
            if (one.said && !one.since && one.until > 0)
                one.since = began(one.until)
        return (current.length > 0 ? [{ name: current, now: true, said: true, since: since || began(Infinity) }] : []).concat(out)
    }
    readonly property int count: all.length
    readonly property var rows: few > 0 ? all.filter(n => !n.now && !n.off).slice(0, few) : all
    readonly property int earlier: all.filter(n => !n.now && !n.off).length

    title: few > 0 ? qsTr("Previous names") : qsTr("Names")

    Repeater {
        model: section.rows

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
                color: row.modelData.now || section.few > 0 ? Theme.text : Theme.textMuted
                opacity: row.modelData.off ? 0.55 : 1
            }
            Label {
                anchors.left: word.right
                anchors.leftMargin: 12
                anchors.right: hide.visible ? hide.left : parent.right
                anchors.rightMargin: hide.visible ? 12 : 0
                anchors.verticalCenter: parent.verticalCenter
                // The day they changed to it. The first name of an account has none that anybody knows.
                text: row.modelData.off ? qsTr("Hidden")
                    : row.modelData.since > 0 ? (section.byMonth ? PeopleWords.month(row.modelData.since) : PeopleWords.day(row.modelData.since))
                    : !row.modelData.said && row.modelData.until > 0 ? qsTr("Seen on this PC %1").arg(PeopleWords.day(row.modelData.until)) : ""
                Accessible.name: row.modelData.since > 0 ? qsTr("Changed to this name: %1").arg(text) : text
                horizontalAlignment: Text.AlignRight
                color: Theme.textMuted
            }
            Button {
                id: hide
                objectName: "nameHide-" + row.index
                visible: section.changing && !row.modelData.now
                enabled: People.available
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: "ghost"
                iconName: row.modelData.off ? "eye" : "eye-off"
                text: row.modelData.off ? qsTr("Show") : qsTr("Hide")
                Accessible.name: (row.modelData.off ? qsTr("Show %1") : qsTr("Hide %1")).arg(row.modelData.name)
                onClicked: People.change(row.modelData.off ? { showName: row.modelData.name } : { hideName: row.modelData.name })
            }
            Rectangle {
                visible: section.few === 0 || row.index < section.rows.length - 1
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    Label {
        width: parent.width
        visible: section.few === 0
        topPadding: 8
        text: (section.changing ? qsTr("Everyone can see your previous names, except the ones you hide.") + " " : "") + qsTr("Mojang no longer shares old names. Portal adds a name when it sees a player change it, so older ones can be missing.")
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.2
    }
}

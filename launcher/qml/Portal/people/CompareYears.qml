import QtQuick
import Portal
import "PeopleWords.js" as PeopleWords

// The hours of two players year by year, two bars side by side on one ground: yours first. All years share one measure.
// What either played before, or without a date, is said under it: it belongs to no year.
Item {
    id: chart

    property var rows: []              // newest first, as Compare.js has them
    property string them
    property color myInk: Theme.accent
    property color theirInk: Theme.inkPale
    property string pickedKey: ""
    property bool focused: false
    property var places: ({})

    signal pointed(string key)
    signal pressed(string key)
    signal showRequested(Item item)

    readonly property var years: rows.filter(r => !r.loose).reverse()
    readonly property var loose: rows.find(r => r.loose) || null
    readonly property real most: years.reduce((m, r) => Math.max(m, r.me || 0, r.them || 0), 1)
    readonly property real slot: Math.min(110, width / Math.max(1, years.length))
    readonly property int tall: 130

    implicitHeight: 30 + tall + 28 + (loose ? 30 : 0)

    Accessible.role: Accessible.Chart
    Accessible.name: qsTr("Hours, year by year")

    // Which bar is whose, in words of the same colour.
    Row {
        spacing: 16
        Row {
            spacing: 7
            Rectangle { width: 18; height: 5; radius: 2; color: chart.myInk; anchors.verticalCenter: parent.verticalCenter }
            Label { text: qsTr("You"); color: Theme.textMuted }
        }
        Row {
            spacing: 7
            Rectangle { width: 18; height: 5; radius: 2; color: chart.theirInk; opacity: 0.7; anchors.verticalCenter: parent.verticalCenter }
            Label { text: chart.them; color: Theme.textMuted }
        }
    }
    Repeater {
        model: chart.years.length

        Item {
            id: year
            required property int index
            readonly property var about: chart.years[index] || ({})
            readonly property string key: about.key || ""
            readonly property bool picked: chart.pickedKey === key && key.length > 0
            readonly property int wide: Math.max(3, Math.min(34, Math.round(chart.slot * 0.36)))
            objectName: "compare-" + key
            x: Math.round(index * chart.slot)
            y: 30
            width: Math.floor(chart.slot)
            height: chart.tall + 26

            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("%1. You: %2. %3: %4.").arg(about.name).arg(about.mineFull || "0").arg(chart.them).arg(about.theirsFull || "0")

            onKeyChanged: chart.places[key] = year
            Component.onCompleted: chart.places[key] = year
            readonly property bool ringed: picked && chart.focused
            onRingedChanged: if (ringed) chart.showRequested(year)

            Rectangle {
                anchors.fill: parent
                anchors.margins: -2
                radius: Theme.radiusSm
                color: year.picked ? Theme.raised : "transparent"
                FocusRing { visible: year.ringed }
            }
            Repeater {
                model: 2
                Rectangle {
                    required property int index
                    readonly property real amount: (index === 0 ? year.about.me : year.about.them) || 0
                    x: Math.round(year.width / 2) + (index === 0 ? -width - 1 : 1)
                    y: chart.tall - height
                    width: year.wide
                    height: amount > 0 ? Math.max(3, Math.round((chart.tall - 6) * amount / chart.most)) : 0
                    topLeftRadius: 3
                    topRightRadius: 3
                    color: index === 0 ? chart.myInk : chart.theirInk
                    opacity: index === 0 ? 1 : 0.7
                }
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: chart.tall + 7
                visible: year.picked || chart.slot >= 40 || (chart.years.length - 1 - year.index) % 2 === 0
                text: chart.slot >= 40 ? year.about.name || "" : "'" + String(year.about.name).slice(2)
                font.family: Theme.fontMono
                font.pixelSize: 11
                color: year.picked ? Theme.text : Theme.textMuted
            }
            HoverHandler { onHoveredChanged: if (hovered) chart.pointed(year.key) }
            TapHandler { onTapped: chart.pressed(year.key) }
        }
    }
    Rectangle {
        y: 30 + chart.tall
        width: Math.round(chart.years.length * chart.slot)
        height: 1
        color: Theme.lineStrong
    }
    Label {
        visible: chart.loose !== null
        y: 30 + chart.tall + 36
        width: parent.width
        text: chart.loose ? qsTr("Earlier, or without a date: you %1, %2 %3 hours.").arg(chart.loose.mineFull || "0").arg(chart.them).arg(chart.loose.theirsFull || "0") : ""
        color: Theme.textMuted
    }
}

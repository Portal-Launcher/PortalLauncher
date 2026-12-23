import QtQuick
import Portal
import Portal.Backend
import "../stats/StatsWords.js" as Words
import "PeopleWords.js" as PeopleWords

// What the two of you have played together, in a sentence: how many evenings, since when and mostly in what. It opens the
// evenings, and the pack, the world and the pictures lead to where they are. All of it is from this PC and seen by nobody
// else, so it is here for somebody who is no friend too. Evenings together, never when they were last there.
Column {
    id: us

    property string personId: ""

    readonly property var all: Evenings.revision >= 0 && personId.length > 0 ? Evenings.together(personId) : ({ evenings: 0 })
    readonly property int count: all.evenings || 0
    readonly property var packs: all.packs || []
    readonly property var worlds: (all.worlds || []).filter(w => w.there)
    readonly property var pictures: all.pictures || ({})
    property bool open: false
    property bool unfolded: false
    readonly property var evenings: open && Evenings.revision >= 0 ? Evenings.eveningsWith(personId) : []

    readonly property string said: {
        if (count === 0)
            return ""
        const pack = packs.length > 0 ? packs[0].name : ""
        if (count === 1)
            return pack.length > 0 ? qsTr("You met once, on %1, in %2.").arg(PeopleWords.day(all.first)).arg(pack) : qsTr("You met once, on %1.").arg(PeopleWords.day(all.first))
        const often = all.atLeast ? qsTr("At least %Ln evenings together", "", count) : qsTr("%Ln evenings together", "", count)
        const since = qsTr("%1 since %2").arg(often).arg(PeopleWords.month(all.first))
        if (pack.length === 0)
            return qsTr("%1.").arg(since)
        return packs.length === 1 ? qsTr("%1, in %2.").arg(since).arg(pack) : qsTr("%1, mostly in %2.").arg(since).arg(pack)
    }

    onPersonIdChanged: {
        open = false
        unfolded = false
        day.clear()
    }

    objectName: "profileTogether"
    visible: count > 0
    spacing: 4

    HomeRow {
        id: sentence
        objectName: "togetherSaid"
        x: -10
        width: Math.min(parent.width + 20, words.implicitWidth + 48)
        height: words.height + 16
        current: activeFocus
        activeFocusOnTab: true
        onActivated: {
            us.open = !us.open
            if (!us.open)
                day.clear()
        }
        Keys.onReturnPressed: activated()
        Keys.onEnterPressed: activated()
        Keys.onSpacePressed: activated()
        Accessible.role: Accessible.Button
        Accessible.name: us.said
        Accessible.description: us.open ? qsTr("Hides the evenings") : qsTr("Shows the evenings")

        Label {
            id: words
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, us.width - 28)
            text: us.said
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Icon {
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            name: us.open ? "chevron-up" : "chevron-down"
            size: 14
            color: Theme.textDim
        }
    }

    Flow {
        x: -10
        width: parent.width + 10
        spacing: 4

        Repeater {
            model: us.packs.filter(p => p.known)

            Button {
                required property var modelData
                objectName: "togetherPack"
                size: "sm"
                variant: "ghost"
                iconName: "package"
                text: modelData.name
                tip: qsTr("%Ln evenings together", "", modelData.evenings)
                onClicked: App.navigateRequested("instance", { id: modelData.instanceId })
            }
        }
        Repeater {
            model: us.worlds

            Button {
                required property var modelData
                readonly property var inst: Library.revision >= 0 ? Library.byId(modelData.instanceId) : null
                objectName: "togetherWorld"
                visible: inst !== null
                enabled: inst !== null && !inst.running
                size: "sm"
                variant: "ghost"
                iconName: "play"
                text: modelData.name
                tip: qsTr("Play this world, %Ln evenings together", "", modelData.evenings)
                Accessible.name: qsTr("Play %1").arg(modelData.name)
                onClicked: Library.launch(inst, { world: modelData.folder })
            }
        }
        Button {
            objectName: "togetherPictures"
            visible: (us.pictures.count || 0) > 0
            size: "sm"
            variant: "ghost"
            iconName: "images"
            text: qsTr("%Ln pictures", "", us.pictures.count || 0)
            tip: qsTr("Taken while they were in the same game")
            onClicked: App.navigateRequested("instance", { id: us.pictures.instanceId, tab: "screenshots", withPlayer: us.personId })
        }
    }

    // Every evening, the newest first. One opens what was played.
    Column {
        visible: us.open
        width: parent.width

        Repeater {
            model: us.open ? (us.evenings.length > 10 && !us.unfolded ? 8 : us.evenings.length) : 0

            HomeRow {
                id: row
                required property int index
                readonly property var it: us.evenings[index] || ({ from: 0, to: 0, name: "", place: "", seconds: 0 })
                objectName: "togetherEvening-" + index
                x: -10
                width: us.width + 20
                height: 36
                clickable: it.seconds >= 60
                current: activeFocus
                activeFocusOnTab: true
                onActivated: if (clickable) day.show(Words.longDate(it.from), it.from, it.to, 0, row)
                Keys.onReturnPressed: activated()
                Keys.onEnterPressed: activated()
                Keys.onSpacePressed: activated()
                Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
                Accessible.name: [date.text, where.text, time.text].filter(t => t.length > 0).join(", ")

                Label {
                    id: date
                    x: 10
                    width: 130
                    anchors.verticalCenter: parent.verticalCenter
                    text: PeopleWords.day(row.it.from)
                    tabular: true
                }
                Label {
                    id: where
                    x: 146
                    width: time.x - x - 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: [row.it.place, row.it.name].filter(t => (t || "").length > 0).join(", ")
                    color: Theme.textMuted
                    elide: Text.ElideRight
                }
                Label {
                    id: time
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.it.seconds >= 60 ? Words.span(row.it.seconds) : ""
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
            }
        }
        Button {
            visible: us.evenings.length > 10
            x: -8
            variant: "ghost"
            size: "sm"
            text: us.unfolded ? qsTr("Show fewer") : qsTr("Show all %1").arg(us.evenings.length)
            trailingIconName: us.unfolded ? "chevron-up" : "chevron-down"
            onClicked: us.unfolded = !us.unfolded
        }
        StatsDay {
            id: day
            objectName: "togetherDay"
            width: parent.width
        }
        Label {
            visible: Evenings.looking
            topPadding: 6
            text: qsTr("Portal is still reading older logs, so there may be more.")
            role: "small"
            color: Theme.textDim
        }
    }
}

import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// What a bar, a day or a year of the charts stands for: the packs that were played, for how long, in which worlds, who was
// there, and what came of it. It opens under the chart that was pressed. Each thing in it leads to that thing.
Item {
    id: day

    // One instance, or empty for all; one player, or empty for everybody.
    property string instanceId: ""
    property string player: ""
    // What has the keyboard back when this closes.
    property Item opener: null
    // Said when there is nothing on this PC about a time that was played.
    property string elsewhere: qsTr("These hours are from another PC, or from before Portal kept a history.")

    property real from: 0
    property real to: 0
    property string title: ""
    // What the chart said, to tell hours this PC knows nothing about.
    property real expected: 0
    // An hour of the week, whose days are listed first; -1 for none.
    property int slot: -1
    property bool unfolded: false

    readonly property bool dayOpen: to > from
    readonly property bool shown: dayOpen || slot >= 0
    readonly property var answer: dayOpen && Evenings.revision >= 0 ? Evenings.between(from, to, instanceId, player) : ({ rows: [], seconds: 0, byPack: false })
    readonly property var rows: answer.rows
    readonly property int count: rows.length
    readonly property int rowsShown: count > 8 && !unfolded ? 6 : count
    readonly property var hourDays: slot >= 0 && !dayOpen && Evenings.revision >= 0 ? Evenings.hourDays(slot, instanceId, player) : []
    // Hours that are in the chart and in no row, once that is worth saying.
    readonly property real missing: count > 0 && expected - answer.seconds >= Math.max(1800, expected * 0.1) ? expected - answer.seconds : 0
    readonly property bool narrow: width < 460

    // Pressing the same thing again closes it.
    function show(title, from, to, expected, opener) {
        if (dayOpen && slot < 0 && day.from === from && day.to === to) {
            close()
            return
        }
        slot = -1
        unfolded = false
        day.title = title
        day.expected = expected || 0
        day.opener = opener || null
        day.from = from
        day.to = to
        arrive()
    }
    function showHour(title, slot, opener) {
        if (day.slot === slot && !dayOpen) {
            close()
            return
        }
        clear()
        day.title = title
        day.opener = opener || null
        day.slot = slot
        arrive()
    }
    property string hourTitle: ""
    function showDayOfHour(one) {
        hourTitle = title
        title = Words.dayName(one.from)
        expected = 0
        unfolded = false
        from = one.from
        to = one.to
        arrive()
    }
    function backToHour() {
        from = 0
        to = 0
        title = hourTitle
        arrive()
    }
    function clear() {
        from = 0
        to = 0
        slot = -1
        unfolded = false
        expected = 0
    }
    function close() {
        const back = holdsFocus() ? opener : null
        clear()
        if (back)
            back.forceActiveFocus()
    }
    function holdsFocus() {
        for (let at = Window.window ? Window.window.activeFocusItem : null; at; at = at.parent)
            if (at === day)
                return true
        return false
    }
    function arrive() {
        Qt.callLater(() => {
            if (!day.shown)
                return
            day.Accessible.announce([day.title, day.dayOpen && day.answer.seconds >= 60 ? Words.span(day.answer.seconds) : ""].concat(day.dayOpen ? day.rows.slice(0, 3).map(r => r.name) : []).filter(t => t.length > 0).join(", "))
            day.bringIntoView()
        })
    }
    // The page may end just under the chart: this comes up far enough to be seen.
    function bringIntoView() {
        let page = parent
        while (page && page.contentY === undefined)
            page = page.parent
        if (!page || page.originY === undefined)
            return
        const top = mapToItem(page.contentItem, 0, 0).y
        const need = top + Math.min(height, 280) + 24 - page.height
        const most = page.originY + page.contentHeight + page.bottomMargin - page.height
        if (page.contentY >= need)
            return
        glide.target = page
        glide.to = Math.min(need, Math.max(page.contentY, most))
        glide.restart()
    }
    NumberAnimation {
        id: glide
        property: "contentY"
        duration: Theme.reduceMotion ? 0 : 280
        easing.type: Easing.OutCubic
    }

    function clock(ms) {
        return new Date(ms).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }
    function go(id, args) {
        App.navigateRequested("instance", Object.assign({ id: id }, args || {}))
    }
    function changed(mods) {
        const out = []
        if (mods.added > 0)
            out.push(qsTr("%Ln mods added", "", mods.added))
        if (mods.updated > 0)
            out.push(qsTr("%Ln mods updated", "", mods.updated))
        if (mods.removed > 0)
            out.push(qsTr("%Ln mods removed", "", mods.removed))
        return out.join(", ")
    }

    objectName: "statsDay"
    visible: shown
    implicitHeight: shown ? body.height + 36 : 0
    height: implicitHeight

    Accessible.role: Accessible.Grouping
    Accessible.name: title

    Keys.onEscapePressed: close()
    onInstanceIdChanged: clear()
    onPlayerChanged: clear()

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: Theme.line
    }

    Column {
        id: body
        x: 18
        y: 18
        width: parent.width - 36
        spacing: 12

        Item {
            width: parent.width
            height: 30

            IconButton {
                id: back
                objectName: "statsDayBack"
                visible: day.slot >= 0 && day.dayOpen
                x: -6
                extent: 30
                iconName: "arrow-left"
                tip: qsTr("Back to the days")
                onClicked: day.backToHour()
            }
            Label {
                id: name
                x: back.visible ? 30 : 0
                width: Math.min(implicitWidth, parent.width - x - 44 - total.width)
                anchors.verticalCenter: parent.verticalCenter
                text: day.title
                role: "title"
                elide: Text.ElideRight
            }
            Label {
                id: total
                anchors.left: name.right
                anchors.leftMargin: 12
                anchors.baseline: name.baseline
                visible: day.dayOpen && Math.max(day.expected, day.answer.seconds) >= 60
                text: visible ? Words.span(Math.max(day.expected, day.answer.seconds)) : ""
                color: Theme.textMuted
                tabular: true
            }
            IconButton {
                objectName: "statsDayClose"
                anchors.right: parent.right
                anchors.rightMargin: -6
                extent: 30
                iconName: "x"
                tip: qsTr("Close")
                onClicked: day.close()
            }
        }

        // The days that filled one hour of the week.
        Flow {
            visible: day.slot >= 0 && !day.dayOpen
            width: parent.width
            spacing: 6

            Repeater {
                model: Math.min(day.hourDays.length, day.unfolded ? 400 : 12)

                Button {
                    required property int index
                    readonly property var one: day.hourDays[index] || ({ from: 0, to: 0, seconds: 0 })
                    objectName: "statsHourDay-" + index
                    size: "sm"
                    text: qsTr("%1, %2").arg(Words.date(one.from)).arg(Words.span(one.seconds))
                    onClicked: day.showDayOfHour(one)
                }
            }
            Button {
                visible: day.hourDays.length > 12
                variant: "ghost"
                size: "sm"
                text: day.unfolded ? qsTr("Show fewer") : qsTr("Show all %1").arg(day.hourDays.length)
                trailingIconName: day.unfolded ? "chevron-up" : "chevron-down"
                onClicked: day.unfolded = !day.unfolded
            }
        }

        Label {
            visible: day.dayOpen && day.count === 0
            width: parent.width
            text: day.elsewhere
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }

        Repeater {
            // By number, so that a picture that arrives late does not make the rows anew under the keyboard.
            model: day.rowsShown

            Column {
                id: row
                required property int index
                readonly property var it: day.rows[index] || ({ instanceId: "", name: "", known: false, start: 0, end: 0, seconds: 0, times: 0, places: [], people: [], others: 0, pictures: [], shots: [], advancements: [], mods: {}, crashes: 0 })
                readonly property var inst: it.known && Library.revision >= 0 ? Library.byId(it.instanceId) : null
                readonly property real indent: day.narrow || day.instanceId.length > 0 ? 0 : 92
                width: body.width
                spacing: 6

                HomeRow {
                    id: head
                    objectName: "statsDayRow-" + row.index
                    x: -8
                    width: parent.width + 16
                    height: day.instanceId.length > 0 ? 36 : 58
                    clickable: row.it.known && day.instanceId.length === 0
                    current: activeFocus
                    activeFocusOnTab: true
                    onActivated: if (clickable) day.go(row.it.instanceId, { tab: "stats" })
                    Keys.onReturnPressed: activated()
                    Keys.onEnterPressed: activated()
                    Keys.onSpacePressed: activated()
                    Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
                    Accessible.name: [row.it.name, when.text, time.text].filter(t => t.length > 0).join(", ")

                    InstanceArt {
                        id: art
                        visible: day.instanceId.length === 0
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 80
                        height: 45
                        radius: Theme.radiusSm
                        instance: row.inst || ({ instanceId: row.it.instanceId, name: row.it.name, posterMark: "", cover: "", coverColor: Theme.obsidian })
                        opacity: row.it.known ? 1 : 0.6
                        decodeSize: Qt.size(192, 108)
                    }
                    Label {
                        id: packName
                        visible: day.instanceId.length === 0
                        anchors.left: art.right
                        anchors.leftMargin: 12
                        anchors.right: time.left
                        anchors.rightMargin: 12
                        y: 10
                        text: row.it.name
                        role: "strong"
                        elide: Text.ElideRight
                    }
                    Label {
                        id: when
                        x: day.instanceId.length === 0 ? 100 : 8
                        width: time.x - x - 12
                        y: day.instanceId.length === 0 ? 31 : (parent.height - height) / 2
                        text: day.answer.byPack ? Words.sessions(row.it.times) : qsTr("%1 to %2").arg(day.clock(row.it.start)).arg(day.clock(row.it.end))
                        role: "small"
                        color: Theme.textMuted
                        elide: Text.ElideRight
                    }
                    Label {
                        id: time
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: Words.span(row.it.seconds)
                        role: "small"
                        tabular: true
                    }
                }

                // Where.
                Repeater {
                    model: Math.min(row.it.places.length, 4)

                    Item {
                        id: where
                        required property int index
                        readonly property var place: row.it.places[index] || ({ kind: "world", key: "", folder: "", name: "", address: "", seconds: 0, there: false })
                        x: row.indent
                        width: row.width - x
                        height: Theme.controlHeightSm

                        Icon {
                            id: mark
                            anchors.verticalCenter: parent.verticalCenter
                            name: where.place.kind === "friend" ? "users" : Words.placeIcon(where.place)
                            size: 14
                            color: Theme.textDim
                        }
                        Label {
                            id: called
                            x: 22
                            width: Math.min(implicitWidth, parent.width - x - (go.visible ? go.width + 8 : 0) - stay.width - 12)
                            anchors.verticalCenter: parent.verticalCenter
                            text: where.place.name
                            role: "small"
                            elide: Text.ElideRight
                        }
                        Label {
                            id: stay
                            anchors.left: called.right
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            visible: row.it.places.length > 1 && where.place.seconds >= 60
                            text: visible ? Words.span(where.place.seconds) : ""
                            role: "small"
                            tabular: true
                            color: Theme.textDim
                        }
                        Button {
                            id: go
                            objectName: "statsDayPlay-" + row.index + "-" + where.index
                            anchors.right: parent.right
                            visible: where.place.there && row.inst !== null && !row.inst.running
                            size: "sm"
                            variant: "ghost"
                            iconName: "play"
                            text: qsTr("Play")
                            Accessible.name: qsTr("Play %1").arg(where.place.name)
                            onClicked: Library.launch(row.inst, where.place.kind === "world" ? { world: where.place.folder } : { server: where.place.address })
                        }
                    }
                }

                // With whom.
                Flow {
                    visible: row.it.people.length > 0
                    x: row.indent - 6
                    width: row.width - x
                    spacing: 2

                    Repeater {
                        model: Math.min(row.it.people.length, 6)

                        HomeRow {
                            id: person
                            required property int index
                            readonly property var who: row.it.people[index] || ({ id: "", name: "" })
                            objectName: "statsDayPerson-" + row.index + "-" + index
                            width: Math.min(face.width + them.implicitWidth + 24, row.width - row.indent)
                            height: 34
                            current: activeFocus
                            activeFocusOnTab: true
                            onActivated: People.open(who.id, who.name)
                            Keys.onReturnPressed: activated()
                            Keys.onEnterPressed: activated()
                            Keys.onSpacePressed: activated()
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("With %1").arg(who.name)

                            FriendAvatar {
                                id: face
                                x: 6
                                anchors.verticalCenter: parent.verticalCenter
                                size: 22
                                name: person.who.name
                                minecraftUuid: person.who.id
                                bust: true
                            }
                            Label {
                                id: them
                                x: 36
                                width: parent.width - x - 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: person.who.name
                                role: "small"
                                elide: Text.ElideRight
                            }
                        }
                    }
                    Label {
                        readonly property int more: row.it.others + Math.max(0, row.it.people.length - 6)
                        visible: more > 0
                        height: 34
                        leftPadding: 8
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("and %1 more").arg(more)
                        role: "small"
                        color: Theme.textDim
                    }
                }

                // The pictures; pressing one opens the viewer with those of this time.
                Row {
                    id: strip
                    readonly property int fits: Math.max(1, Math.floor((row.width - row.indent + 6) / 102))
                    readonly property int drawn: Math.min(row.it.pictures.length, fits)
                    visible: row.it.pictures.length > 0
                    x: row.indent
                    spacing: 6

                    Repeater {
                        model: strip.drawn

                        Cover {
                            id: shot
                            required property int index
                            readonly property var picture: row.it.pictures[index] || ({ shotId: "", thumbnail: "", taken: 0 })
                            // The last one says how many there are besides.
                            readonly property int more: index === strip.drawn - 1 ? row.it.shots.length - strip.drawn : 0
                            objectName: "statsDayShot-" + row.index + "-" + index
                            width: 96
                            height: 54
                            radius: Theme.radiusSm
                            source: picture.thumbnail
                            decodeSize: Qt.size(192, 108)
                            activeFocusOnTab: true
                            function openIt() {
                                day.go(row.it.instanceId, { tab: "screenshots", shot: picture.shotId, shots: row.it.shots })
                            }
                            Keys.onReturnPressed: openIt()
                            Keys.onEnterPressed: openIt()
                            Keys.onSpacePressed: openIt()
                            Accessible.role: Accessible.Button
                            Accessible.name: more > 0 ? qsTr("Picture from %1, and %2 more").arg(day.clock(picture.taken)).arg(more) : qsTr("Picture from %1").arg(day.clock(picture.taken))
                            Accessible.onPressAction: openIt()

                            Rectangle {
                                anchors.fill: parent
                                visible: shot.more > 0
                                radius: Theme.radiusSm
                                color: Theme.artPlate

                                Label {
                                    anchors.centerIn: parent
                                    text: "+" + Words.whole(shot.more)
                                    role: "strong"
                                    color: Theme.onArt
                                }
                            }
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: shot.openIt() }
                            FocusRing { visible: shot.activeFocus }
                        }
                    }
                }

                // What was achieved.
                Row {
                    visible: row.it.advancements.length > 0
                    x: row.indent
                    width: row.width - x
                    spacing: 8

                    Icon {
                        name: "award"
                        size: 14
                        color: Theme.textDim
                        y: 2
                    }
                    Label {
                        objectName: "statsDayDone-" + row.index
                        width: parent.width - 22
                        readonly property var names: row.it.advancements.slice(0, 5).map(a => a.name)
                        readonly property int more: row.it.advancements.length - names.length
                        text: more > 0 ? qsTr("%1 and %2 more").arg(names.join(", ")).arg(more) : names.join(", ")
                        role: "small"
                        wrapMode: Text.WordWrap
                        Accessible.name: qsTr("Advancements: %1").arg(text)
                    }
                }

                Flow {
                    visible: mods.visible || crashed.visible
                    x: mods.visible ? row.indent - 8 : row.indent
                    width: row.width - x
                    spacing: 12

                    Button {
                        id: mods
                        objectName: "statsDayMods-" + row.index
                        visible: row.it.mods.added !== undefined
                        size: "sm"
                        variant: "ghost"
                        iconName: "package"
                        text: visible ? day.changed(row.it.mods) : ""
                        onClicked: day.go(row.it.instanceId, { tab: "content" })
                    }
                    Label {
                        id: crashed
                        visible: row.it.crashes > 0
                        height: Theme.controlHeightSm
                        verticalAlignment: Text.AlignVCenter
                        text: row.it.crashes === 1 ? qsTr("Crashed once") : qsTr("Crashed %1 times").arg(row.it.crashes)
                        role: "small"
                        color: Theme.textMuted
                    }
                }
                Item {
                    visible: row.index < day.rowsShown - 1
                    width: 1
                    height: 4
                }
            }
        }

        Button {
            objectName: "statsDayMore"
            visible: day.dayOpen && day.count > 8
            x: -8
            variant: "ghost"
            size: "sm"
            text: day.unfolded ? qsTr("Show fewer") : qsTr("Show all %1").arg(day.count)
            trailingIconName: day.unfolded ? "chevron-up" : "chevron-down"
            onClicked: day.unfolded = !day.unfolded
        }
        Label {
            visible: day.dayOpen && day.missing > 0
            width: parent.width
            text: qsTr("Another %1 are from another PC, or from before Portal kept a history.").arg(Words.span(day.missing))
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
        }
    }
}

import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// Every badge there is: what it is for, and how to come by it. Above them the ones you show, in your order. Pressing one
// of yours puts it on your profile or takes it off; the staff one always shows and is not counted.
//
// People.showBadges() opens it from anywhere. Without a Portal account it is only the guide.
Dialog {
    id: picker
    objectName: "badgePicker"

    readonly property var mine: People.mine
    readonly property bool ready: People.available && mine.state === "ready"
    readonly property var have: ready ? mine.badges || [] : []
    readonly property bool staff: have.some(b => b.id === "staff")
    // What is chosen, as far as it is still theirs. Nothing chosen yet means the one for being early, as the service has it.
    readonly property var on: ((mine.pins && mine.pins.badges) || ["early"]).filter(id => id !== "staff" && have.some(b => b.id === id)).slice(0, PeopleWords.badgesShown)
    // What was new when this was opened stays marked until it is closed.
    property var fresh: []
    property string said: ""           // what became of asking for the creator badge
    property string saidWhy: ""
    readonly property bool wide: width >= 620

    signal navigate(string to, var args)

    function owned(id) { return have.find(b => b.id === id) || null }
    // The badges are made anew in the new order. Each slides there from where it was, so the eye can follow it.
    property var was: ({})
    property string moved: ""          // the one it was done to, which goes over the others
    function put(ids, id) {
        const from = {}
        for (let i = 0; i < chosen.count; ++i)
            from[chosen.itemAt(i).modelData] = chosen.itemAt(i).x
        moved = id
        was = from
        People.change({ pins: { badges: ids } })
        was = {}
    }
    function toggle(id) {
        if (on.indexOf(id) >= 0)
            put(on.filter(b => b !== id), id)
        else if (on.length < PeopleWords.badgesShown)
            put(on.concat([id]), id)
    }
    function move(from, to) {
        if (to < 0 || to >= on.length || from === to)
            return
        const next = on.slice()
        next.splice(to, 0, next.splice(from, 1)[0])
        put(next, next[to])
    }
    // With the keyboard, which stays on the badge it moved. The picker does it: the one that was pressed is gone by then.
    function step(from, to) {
        if (to < 0 || to >= on.length)
            return
        move(from, to)
        Qt.callLater(() => { const there = chosen.itemAt(to); if (there) there.forceActiveFocus(Qt.TabFocusReason) })
    }
    // Told once: they are not new the next time.
    function seen() {
        const news = have.filter(b => b.isNew)
        if (news.length === 0)
            return
        fresh = fresh.concat(news.map(b => b.id))
        People.change({ badgesSeen: news.map(b => b.n ? b.id + ":" + b.n : b.id) })
    }
    // For scripted runs.
    function probe() { return { have: have.map(b => b.id), on: on, fresh: fresh, said: said } }

    width: Math.min(760, roomWide - 48)
    title: qsTr("Badges")
    subtitle: ready ? qsTr("Show up to five on your profile. Drag them into the order you like.") : qsTr("What each one is for, and how to get it.")

    onAboutToShow: {
        said = ""
        fresh = []
        if (People.available && (!mine.state || mine.state === "failed" || mine.state === "offline"))
            People.loadMine()
        else
            seen()
    }
    onReadyChanged: if (ready && opened) seen()

    Connections {
        target: People
        function onCreatorChecked(problem, message) {
            picker.said = problem.length > 0 ? problem : "yours"
            picker.saidWhy = message
        }
    }

    Column {
        width: parent.width
        spacing: 0

        // ---- The ones you show

        Item {
            id: shelf
            visible: picker.ready
            width: parent.width
            height: visible ? 112 : 0
            readonly property int places: PeopleWords.badgesShown
            readonly property real slot: Math.min(116, width / (places + (picker.staff ? 1 : 0)))

            Repeater {
                model: shelf.places

                // An empty place is only a line to put something on.
                Rectangle {
                    required property int index
                    visible: index >= picker.on.length
                    x: (index + (picker.staff ? 1 : 0)) * shelf.slot + 12
                    y: 88
                    width: shelf.slot - 24
                    height: 2
                    radius: 1
                    color: Theme.lineStrong
                }
            }
            BadgeTurn {
                visible: picker.staff
                x: (shelf.slot - width) / 2
                y: 8
                width: 84
                height: 84
                badge: "staff"
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Portal staff, always shown")
            }
            Repeater {
                id: chosen
                model: picker.on

                Item {
                    id: held
                    required property string modelData
                    required property int index
                    readonly property var badge: picker.owned(modelData) || ({})
                    readonly property var about: PeopleWords.badge(modelData, badge.n)
                    readonly property real home: (index + (picker.staff ? 1 : 0)) * shelf.slot
                    objectName: "badgeShown-" + modelData

                    // How far it still is from its place, while it slides there.
                    property real away: 0
                    x: home + away
                    // Room above for the ring around it.
                    y: 4
                    width: shelf.slot
                    height: 96
                    z: drag.active || (slide.running && picker.moved === modelData) ? 2 : 1
                    activeFocusOnTab: true
                    function comeFrom(left) {
                        if (left === undefined || left === home || Theme.reduceMotion)
                            return
                        away = left - home
                        slide.restart()
                    }
                    Component.onCompleted: comeFrom(picker.was[modelData])
                    NumberAnimation { id: slide; target: held; property: "away"; to: 0; duration: Theme.normal; easing.type: Easing.OutCubic }

                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("%1, place %2 of %3").arg(about.name).arg(index + 1).arg(picker.on.length)
                    Accessible.description: qsTr("Removes it from your profile. The left and right arrow keys move it.")
                    Accessible.onPressAction: picker.toggle(modelData)
                    Keys.onReturnPressed: picker.toggle(modelData)
                    Keys.onEnterPressed: picker.toggle(modelData)
                    Keys.onSpacePressed: picker.toggle(modelData)
                    Keys.onDeletePressed: picker.toggle(modelData)
                    Keys.onLeftPressed: picker.step(index, index - 1)
                    Keys.onRightPressed: picker.step(index, index + 1)

                    BadgeTurn {
                        x: (parent.width - width) / 2
                        y: 4
                        width: 84
                        height: 84
                        badge: held.modelData
                        known: held.about.known
                        scale: drag.active && !Theme.reduceMotion ? 1.08 : 1
                        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                    }
                    FocusRing { visible: held.activeFocus }
                    Tip { text: held.about.name; shown: over.hovered && !drag.active }
                    HoverHandler { id: over; cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor }
                    DragHandler {
                        id: drag
                        xAxis.enabled: true
                        yAxis.enabled: false
                        onActiveChanged: {
                            if (active) {
                                slide.stop()
                                held.away = 0
                                return
                            }
                            const left = held.x
                            const to = Math.max(0, Math.min(picker.on.length - 1, Math.round(held.x / shelf.slot) - (picker.staff ? 1 : 0)))
                            if (to !== held.index) {
                                picker.move(held.index, to)
                                return
                            }
                            picker.moved = held.modelData
                            held.x = Qt.binding(() => held.home + held.away)
                            held.comeFrom(left)
                        }
                    }
                }
            }
            Label {
                visible: picker.on.length === 0 && !picker.staff
                y: 34
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: picker.have.length > 0 ? qsTr("You aren't showing any badges. Pick one of yours to show it here.") : qsTr("You don't have any badges yet. See below how to get one.")
                color: Theme.textMuted
            }
        }
        Label {
            visible: picker.ready && picker.mine.who && picker.mine.who.badges === "nobody"
            width: parent.width
            bottomPadding: 12
            text: qsTr("Your badges are set to \"Only you\", so nobody else sees these.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Row {
            visible: People.available && !picker.ready && picker.mine.state !== "loading" && !!picker.mine.state
            height: visible ? 52 : 0
            spacing: 12
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Portal can't be reached, so it can't show which badges you have.")
                color: Theme.textMuted
            }
            Button {
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                text: qsTr("Try again")
                onClicked: People.loadMine()
            }
        }

        // ---- Every one of them

        Repeater {
            model: {
                const ids = PeopleWords.badgeIds
                const yours = ids.filter(id => picker.owned(id) !== null)
                return yours.concat(ids.filter(id => picker.owned(id) === null))
            }

            Item {
                id: row
                required property string modelData
                required property int index
                readonly property var badge: picker.owned(modelData)
                readonly property bool has: badge !== null
                readonly property var about: PeopleWords.badge(modelData, has ? badge.n : 0)
                readonly property bool on: modelData === "staff" ? has : picker.on.indexOf(modelData) >= 0
                readonly property bool full: !on && picker.on.length >= PeopleWords.badgesShown
                readonly property bool creator: modelData === "creator" && !has && picker.ready
                readonly property string answer: !creator || picker.said.length === 0 ? "" : picker.said === "not_linked" ? qsTr("Connect your Modrinth account first.") : picker.saidWhy
                // The first one you do not have begins the second half.
                readonly property bool opensRest: !has && picker.have.length > 0 && index === picker.have.filter(b => PeopleWords.badgeIds.indexOf(b.id) >= 0).length
                objectName: "badgeRow-" + modelData

                width: parent.width
                height: (opensRest ? 46 : 0) + Math.max(88, words.height + 24)

                Label {
                    visible: row.opensRest
                    y: 14
                    text: qsTr("All badges")
                    role: "title"
                }
                Rectangle {
                    visible: row.index > 0 && !row.opensRest
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Item {
                    id: line
                    y: row.opensRest ? 46 : 0
                    width: parent.width
                    height: parent.height - y

                    BadgeTurn {
                        id: thing
                        x: 2
                        anchors.verticalCenter: parent.verticalCenter
                        width: 72
                        height: 72
                        badge: row.modelData
                        // Not yours: there to see, and not lit.
                        opacity: row.has || !picker.ready ? 1 : 0.5
                        turn: look.hovered && !Theme.reduceMotion ? (look.point.position.x / width - 0.5) * 0.3 : 0
                        HoverHandler { id: look }
                    }
                    Column {
                        id: words
                        x: 90
                        width: parent.width - x - (act.visible ? act.width + 16 : 0)
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Row {
                            spacing: 8
                            Label { id: called; text: row.about.name; role: "strong"; font.pixelSize: 15 }
                            Label {
                                anchors.baseline: called.baseline
                                text: picker.fresh.indexOf(row.modelData) >= 0 ? qsTr("New")
                                    : row.has ? "" : PeopleWords.badgeGiven(row.modelData, picker.mine.earlyUntil || 0)
                                role: "small"
                                color: picker.fresh.indexOf(row.modelData) >= 0 ? Theme.accentText : Theme.textDim
                            }
                        }
                        Label {
                            width: parent.width
                            text: row.about.says
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            lineHeight: 1.2
                        }
                        Label {
                            width: parent.width
                            text: row.has ? (row.modelData === "staff" ? row.about.how : row.about.since.arg(PeopleWords.month(row.badge.at))) : row.about.how
                            role: "small"
                            color: Theme.textDim
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            lineHeight: 1.2
                        }
                        Label {
                            visible: text.length > 0
                            width: parent.width
                            text: row.answer
                            role: "small"
                            color: Theme.text
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            Accessible.role: Accessible.AlertMessage
                            Accessible.name: text
                        }
                    }
                    Item {
                        id: act
                        visible: row.has && row.modelData !== "staff" || row.creator
                        width: row.creator ? ask.width : onOff.width
                        height: parent.height
                        anchors.right: parent.right
                        anchors.rightMargin: 4

                        Switch {
                            id: onOff
                            objectName: "badgeOn-" + row.modelData
                            visible: row.has
                            anchors.verticalCenter: parent.verticalCenter
                            checked: row.on
                            enabled: !row.full
                            Accessible.name: qsTr("Show %1 on your profile").arg(row.about.name)
                            onToggled: picker.toggle(row.modelData)
                        }
                        Tip { text: qsTr("You're already showing five. Remove one first."); shown: row.full && fullOver.hovered }
                        HoverHandler { id: fullOver; enabled: row.full }
                        Button {
                            id: ask
                            objectName: "badgeCheckCreator"
                            visible: row.creator
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            busy: People.checkingCreator
                            text: picker.said === "not_linked" ? qsTr("Connect") : qsTr("Check")
                            onClicked: {
                                if (picker.said === "not_linked") {
                                    picker.close()
                                    picker.navigate("settings", { section: "portal", query: qsTr("Modrinth") })
                                } else {
                                    People.checkCreator()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

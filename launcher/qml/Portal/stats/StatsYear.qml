import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// One year in full: every month, the packs, who was there, the mods, the servers and what was achieved, in the look of
// the statistics around it. From the Portal account, which knows every PC, or from what is on this one. A part shows only
// when it has something, and a year with little in it stays short.
FocusScope {
    id: page

    signal navigate(string page, var args)
    signal yearPicked(int year)
    signal backRequested()

    property int year: 0
    // Whether the player keeps statistics with a Portal account.
    property bool account: false

    readonly property int gutter: 28
    readonly property int gap: 44
    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property bool wide: usable >= 860
    readonly property int now: new Date().getFullYear()
    readonly property var years: {
        const known = Object.keys((People.life && People.life.years) || {}).map(Number).filter(y => y > 2008 && y < now)
        if (year > 0 && year < now && known.indexOf(year) < 0)
            known.push(year)
        return [now].concat(known.sort((a, b) => b - a))
    }

    readonly property var it: Year.revision >= 0 && year > 0 ? Year.year(year, account) : ({ state: "loading", seconds: 0 })
    readonly property bool fromAccount: it.source === "account"
    readonly property bool some: (it.seconds || 0) >= 60
    // Nothing is known yet and the answer is on its way.
    readonly property bool waiting: it.state === "loading" && !fromAccount && !some
    readonly property bool late: it.state === "offline" || it.state === "failed"
    // Under ten hours a year has three parts at most.
    readonly property var parts: {
        const all = [
            { key: "packs", n: (it.packs || []).length }, { key: "people", n: (it.people || []).length }, { key: "done", n: (it.advancements || []).length },
            { key: "mods", n: (it.mods || []).length }, { key: "servers", n: (it.servers || []).length }
        ].filter(p => p.n > 0).map(p => p.key)
        return (it.seconds || 0) < 36000 ? all.slice(0, 2) : all
    }

    function ask() {
        if (account && year > 0)
            Year.want(year)
    }
    function showTop() {
        flick.contentY = flick.originY - flick.topMargin
    }

    onYearChanged: {
        months.clear()
        done.open = false
        Qt.callLater(ask)
        Qt.callLater(showTop)
    }
    onAccountChanged: Qt.callLater(ask)
    Component.onCompleted: Qt.callLater(() => {
        ask()
        back.forceActiveFocus()
    })
    onLateChanged: if (late) Accessible.announce(stateText.text)

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Your year %1").arg(page.year)
    Keys.onEscapePressed: backRequested()

    Rectangle {
        anchors.fill: parent
        color: Theme.window
    }

    Flickable {
        id: flick
        objectName: "statsYearScroll"
        anchors.fill: parent
        clip: true
        topMargin: header.height + 8
        bottomMargin: 32
        contentWidth: width
        contentHeight: column.height
        boundsBehavior: Flickable.StopAtBounds
        Component.onCompleted: contentY = originY - topMargin

        SmoothWheel {
            flickable: flick
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: header.height + 3
        }

        Column {
            id: column
            x: page.gutter
            width: page.usable
            spacing: page.gap

            // Where the numbers are from, when that is not simply the account, as of now.
            Row {
                objectName: "statsYearState"
                visible: stateText.text.length > 0
                width: parent.width
                spacing: 10

                Spinner {
                    id: turning
                    visible: page.it.state === "loading"
                    width: 16
                    height: 16
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    id: stateText
                    width: Math.min(implicitWidth, parent.width - (turning.visible ? 26 : 0) - (again.visible ? again.width + 10 : 0))
                    anchors.verticalCenter: parent.verticalCenter
                    text: {
                        const from = page.fromAccount && page.it.at > 0 ? qsTr("These numbers are from %1.").arg(Words.longDate(page.it.at)) : qsTr("These numbers are from this PC only.")
                        if (page.it.state === "loading")
                            return page.some ? qsTr("Asking your Portal account.") + " " + from : qsTr("Asking your Portal account.")
                        if (page.it.state === "offline")
                            return qsTr("Your Portal account cannot be reached right now.") + " " + from
                        if (page.it.state === "failed")
                            return qsTr("Your Portal account did not answer.") + " " + from
                        return page.fromAccount ? "" : page.some ? qsTr("From this PC. With a Portal account that keeps statistics, your other PCs count too.") : ""
                    }
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Button {
                    id: again
                    objectName: "statsYearAgain"
                    visible: page.late
                    size: "sm"
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Try again")
                    onClicked: Year.again(page.year)
                }
            }

            EmptyState {
                objectName: "statsYearEmpty"
                visible: !page.waiting && !page.some
                width: parent.width
                height: Math.max(implicitHeight + 40, flick.height - header.height - 120)
                iconName: "calendar"
                title: page.year === page.now ? qsTr("Nothing played this year yet") : qsTr("Nothing is known of %1").arg(page.year)
                detail: page.year === page.now ? qsTr("Your next game starts it.") : qsTr("Portal has no games on record for this year.")
            }

            Grid {
                id: figures
                visible: page.some || page.waiting
                width: parent.width
                columns: width >= 720 ? 4 : width >= 420 ? 2 : 1
                columnSpacing: 32
                rowSpacing: 20
                readonly property real cellWidth: (width - (columns - 1) * columnSpacing) / columns

                StatsTile {
                    width: figures.cellWidth
                    big: true
                    waiting: page.waiting
                    label: qsTr("Played")
                    value: Words.spanParts(page.it.seconds || 0)[0]
                    unit: Words.spanParts(page.it.seconds || 0)[1]
                    // The year before, neutrally: more is not better.
                    detail: page.it.previous && page.it.previous.seconds >= 60 ? qsTr("In %1 it was %2").arg(page.year - 1).arg(Words.span(page.it.previous.seconds)) : ""
                }
                StatsTile {
                    width: figures.cellWidth
                    big: true
                    waiting: page.waiting
                    label: qsTr("Days played")
                    value: Words.whole(page.it.daysPlayed || 0)
                    detail: page.it.first && page.it.first.start > 0 ? qsTr("The first on %1").arg(Words.date(page.it.first.start)) : ""
                }
                StatsTile {
                    width: figures.cellWidth
                    big: true
                    waiting: page.waiting
                    label: qsTr("Games")
                    value: Words.whole(page.it.plays || 0)
                    detail: page.it.previous && page.it.previous.plays > 0 ? qsTr("In %1 it was %2").arg(page.year - 1).arg(Words.whole(page.it.previous.plays)) : ""
                }
                StatsTile {
                    width: figures.cellWidth
                    big: true
                    waiting: page.waiting
                    label: qsTr("Longest session")
                    value: Words.spanParts(page.it.longest || 0)[0]
                    unit: Words.spanParts(page.it.longest || 0)[1]
                }
            }

            InstancePanel {
                visible: page.some
                objectName: "statsYearMonths"
                width: parent.width
                title: qsTr("Every month")
                spacing: 14

                StatsBars {
                    id: bars
                    width: parent.width
                    kind: "months"
                    endsNow: page.year === page.now
                    // Months that have not begun are left out.
                    buckets: (page.it.months || []).filter(m => m.from <= Date.now()).map(m => ({ start: m.from, seconds: m.seconds, parts: [], played: [], more: 0 }))
                    onOpened: (title, from, to, seconds) => months.show(title, from, to, seconds, bars)
                }
                StatsDay {
                    id: months
                    objectName: "statsYearDay"
                    width: parent.width
                }
            }

            Flow {
                visible: page.some && page.parts.length > 0
                width: parent.width
                spacing: page.gap

                InstancePanel {
                    id: packs
                    visible: page.parts.indexOf("packs") >= 0
                    objectName: "statsYearPacks"
                    width: page.wide ? (page.usable - page.gap) / 2 : page.usable
                    title: qsTr("Packs")

                    Repeater {
                        model: packs.visible ? page.it.packs.slice(0, 8) : []

                        YearLine {
                            required property var modelData
                            width: packs.width
                            name: modelData.name
                            detail: Words.span(modelData.seconds)
                            leads: (modelData.instanceId || "").length > 0
                            onActivated: if (leads) page.navigate("instance", { id: modelData.instanceId, tab: "stats" })
                        }
                    }
                }
                InstancePanel {
                    id: people
                    visible: page.parts.indexOf("people") >= 0
                    objectName: "statsYearPeople"
                    width: page.wide ? (page.usable - page.gap) / 2 : page.usable
                    title: qsTr("Played with")

                    Repeater {
                        model: people.visible ? page.it.people.slice(0, 8) : []

                        YearLine {
                            required property var modelData
                            width: people.width
                            face: modelData.id
                            name: modelData.name
                            detail: modelData.evenings > 0 ? Words.evenings(modelData.evenings, false) : modelData.plays > 0 ? qsTr("%Ln games together", "", modelData.plays) : ""
                            leads: true
                            onActivated: People.open(modelData.id, modelData.name)
                        }
                    }
                }
                InstancePanel {
                    id: mods
                    visible: page.parts.indexOf("mods") >= 0
                    objectName: "statsYearMods"
                    width: page.wide ? (page.usable - page.gap) / 2 : page.usable
                    title: qsTr("Mods that were with you longest")

                    Repeater {
                        model: mods.visible ? page.it.mods.slice(0, 8) : []

                        YearLine {
                            required property var modelData
                            width: mods.width
                            name: modelData.name
                            detail: Words.span(modelData.seconds)
                            leads: (modelData.project || "").length > 0
                            onActivated: if (leads) page.navigate("discover", { projectId: (modelData.site === "curseforge" ? "cf:" : "") + modelData.project, type: "mod" })
                        }
                    }
                }
                InstancePanel {
                    id: servers
                    visible: page.parts.indexOf("servers") >= 0
                    objectName: "statsYearServers"
                    width: page.wide ? (page.usable - page.gap) / 2 : page.usable
                    title: qsTr("Servers")

                    Repeater {
                        model: servers.visible ? page.it.servers.slice(0, 8) : []

                        YearLine {
                            required property var modelData
                            width: servers.width
                            name: modelData.name
                            detail: Words.span(modelData.seconds)
                        }
                    }
                }
                InstancePanel {
                    id: done
                    visible: page.parts.indexOf("done") >= 0
                    objectName: "statsYearDone"
                    width: page.usable
                    title: qsTr("Advancements, in order")
                    note: page.it.advancementCount > 0 ? Words.whole(page.it.advancementCount) : ""

                    property bool open: false
                    readonly property int columns: width >= 860 ? 2 : 1
                    readonly property int total: (page.it.advancements || []).length
                    readonly property int shownCount: total > 12 && !open ? 10 : total

                    // Down one column and then the next, so the order can be read.
                    Grid {
                        id: doneGrid
                        width: parent.width
                        columns: done.columns
                        flow: Grid.TopToBottom
                        rows: Math.ceil(done.shownCount / done.columns)
                        columnSpacing: page.gap

                        Repeater {
                            model: done.visible ? done.shownCount : 0

                            YearLine {
                                required property int index
                                readonly property var one: page.it.advancements[index] || ({ name: "", at: 0 })
                                width: (done.width - (done.columns - 1) * page.gap) / done.columns
                                name: one.name
                                detail: Words.date(one.at)
                            }
                        }
                    }
                    Button {
                        visible: done.total > 12
                        x: -8
                        variant: "ghost"
                        size: "sm"
                        text: done.open ? qsTr("Show fewer") : qsTr("Show all %1").arg(Words.whole(done.total))
                        trailingIconName: done.open ? "chevron-up" : "chevron-down"
                        onClicked: done.open = !done.open
                    }
                }
            }

            // The same year on the website, to look at in a browser.
            Button {
                objectName: "statsYearWebsite"
                visible: page.account && page.some && Together.online
                x: -10
                variant: "ghost"
                text: qsTr("See it on the website")
                trailingIconName: "arrow-up-right"
                onClicked: Together.openWebsite()
            }
        }
    }

    // One line of a list: a name and a figure, which leads somewhere when `leads` is set.
    component YearLine: HomeRow {
        id: line
        property string name: ""
        property string detail: ""
        property string face: ""
        property bool leads: false

        height: 38
        clickable: leads
        current: activeFocus
        activeFocusOnTab: true
        Keys.onReturnPressed: activated()
        Keys.onEnterPressed: activated()
        Keys.onSpacePressed: activated()
        Accessible.role: leads ? Accessible.Button : Accessible.StaticText
        Accessible.name: detail.length > 0 ? qsTr("%1, %2").arg(name).arg(detail) : name

        Loader {
            id: faceSlot
            active: line.face.length > 0
            visible: active
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: FriendAvatar {
                size: 24
                name: line.name
                minecraftUuid: line.face
                bust: true
            }
        }
        Label {
            x: faceSlot.visible ? 40 : 8
            width: figure.x - x - 12
            anchors.verticalCenter: parent.verticalCenter
            text: line.name
            elide: Text.ElideRight
        }
        Label {
            id: figure
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: line.detail
            role: "small"
            tabular: true
            color: Theme.textMuted
        }
    }

    // Over the list as it scrolls.
    Item {
        id: header
        width: parent.width
        height: 78
        z: 2

        Rectangle {
            anchors.fill: parent
            color: Theme.window
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: flick.contentY > flick.originY - flick.topMargin + 2 ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }
        IconButton {
            id: back
            objectName: "statsYearBack"
            x: page.gutter - 8
            anchors.verticalCenter: title.verticalCenter
            iconName: "arrow-left"
            tip: qsTr("Back to Statistics")
            onClicked: page.backRequested()
        }
        Label {
            id: title
            anchors.left: back.right
            anchors.leftMargin: 8
            y: 20
            width: Math.min(implicitWidth, pick.x - x - 12)
            text: qsTr("Your year %1").arg(page.year)
            role: "display"
            elide: Text.ElideRight
        }
        Select {
            id: pick
            objectName: "statsYearPick"
            visible: page.years.length > 1
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            anchors.verticalCenter: title.verticalCenter
            width: 110
            model: page.years.map(String)
            currentIndex: Math.max(0, page.years.indexOf(page.year))
            Accessible.name: qsTr("Year")
            onActivated: index => page.yearPicked(page.years[index])
        }
    }
}

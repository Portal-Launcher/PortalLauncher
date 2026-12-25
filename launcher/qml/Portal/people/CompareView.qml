import QtQuick
import Portal
import Portal.Backend
import "../home"
import "PeopleWords.js" as PeopleWords
import "Compare.js" as Compare

// Two players, one against the other. They stand in front of the packs they play, turned to each other, and between them
// is the one number that is looked at: both sides of it large, and what they are to each other in a sentence. Under them
// is every number both let the other see, as a tile; pointing at one brings it up between the two, and they act it out
// where they can. For every hour played makes forty hours a match for four thousand.
FocusScope {
    id: view
    objectName: "compareView"

    property var page: null
    property string them
    property string pack: ""           // a pack both play, or "" for everything
    property bool each: false          // for every hour played
    property string picked: ""         // the row that is the duel, by its key

    signal closeRequested()

    readonly property var answer: page && People.revision >= 0 ? People.comparison(page.personId) : ({})
    readonly property var me: answer.me || null
    readonly property var other: answer.them || null
    readonly property var both: me && other ? Compare.packsOfBoth(me, other) : []
    readonly property var packs: {
        const out = [{ key: "", title: qsTr("Everything") }]
        for (const key of both) {
            // Its name comes from where it is published, a moment later.
            const about = People.revision >= 0 ? People.pack(key) : ({})
            if (about.state === "ready")
                out.push({ key: key, title: about.title })
        }
        return out
    }
    readonly property bool fair: me && other ? Compare.perHour(me, other, pack) : false
    readonly property bool hourly: each && fair
    readonly property var chapters: me && other ? Compare.chapters(me, other, pack, hourly) : []
    readonly property var rows: chapters.reduce((all, one) => all.concat(one.rows), [])
    readonly property var score: Compare.score(chapters)
    readonly property int at: Math.max(0, rows.findIndex(r => r.key === picked))
    readonly property var duel: rows.length > 0 ? rows[at] : null

    // Why a side is empty. Yours is yours to change, so the way there is here.
    readonly property bool untold: People.life.tell === true
    readonly property bool mineOff: People.life.kept === false
    readonly property bool mineHidden: People.mine.state === "ready" && (People.mine.who || {}).stats === "nobody"
    readonly property bool mineThere: !!me && !!me.stats
    readonly property bool theirsThere: !!other && !!other.stats
    readonly property bool choosing: other !== null && !mineThere && !mineOff && (untold || mineHidden)
    readonly property string missing: !other ? ""
        : !mineThere ? (mineOff ? qsTr("Your play statistics aren't saved to your account, so there's nothing to compare.")
            : untold ? qsTr("Your side is empty because you haven't chosen who can see your profile yet.")
            : mineHidden ? qsTr("Only you can see your statistics, so only %1's are shown here.").arg(them)
            : !me || !me.hours ? qsTr("Your statistics are still uploading to your account. Check back later.")
            : !theirsThere && other.hours ? qsTr("Only your hours can be compared so far. Blocks mined and other numbers come from worlds you each play on your own PC.")
            : qsTr("Only your hours are here so far. Blocks mined and other numbers come from worlds on your PC."))
        : theirsThere ? ""
        : other.hours ? qsTr("Only %1's hours are here so far. Blocks mined and other numbers come from worlds on their PC.").arg(them)
        : qsTr("%1 shows no statistics yet.").arg(them)

    readonly property int gutter: 28
    readonly property int across: Math.min(1240, width - 2 * gutter)
    readonly property bool small: across < 760
    readonly property int barHeight: small ? 100 : 58
    readonly property int over: 22                     // how far the heads reach over the edge
    readonly property int stageHeight: Math.round(Math.max(270, Math.min(430, (height - barHeight) * (small ? 0.43 : 0.5))))
    // The number of whoever is behind: there to read, and never louder than the other.
    readonly property color mineInk: Theme.accent
    readonly property color theirInk: Theme.dark ? Theme.inkPale : Theme.textMuted

    // What the figures do for it. Not for ever: a walk that never ends is not looked at, and costs.
    property string act: ""
    function play() {
        // Who sits down is out of the picture.
        const next = duel && duel.act !== "sit" ? duel.act || "" : ""
        const moves = next === "walk" || next === "jump"
        // Wings are how somebody is, and stay as long as their number does.
        act = moves && Theme.reduceMotion ? "" : next
        if (moves)
            enough.restart()
        else
            enough.stop()
    }
    onDuelChanged: Qt.callLater(play)
    onRowsChanged: if (picked.length === 0 && rows.length > 0) picked = Compare.opening(chapters) || rows[0].key
    Timer { id: enough; interval: 7000; onTriggered: view.act = "" }

    function pick(key, bySomebody) {
        picked = key
        if (bySomebody && duel)
            tape.Accessible.announce(qsTr("%1. You: %2. %3: %4. %5").arg(duel.name).arg(duel.mineFull).arg(them).arg(duel.theirsFull).arg(Compare.sentence(duel, them)))
    }
    function arrive(byKey) {
        if (!People.mine.state)
            People.loadMine()
        if (byKey)
            tape.forceActiveFocus(Qt.TabFocusReason)
        else
            view.forceActiveFocus()
    }
    // For scripted runs.
    function probe() {
        return { state: answer.state, rows: rows.length, pack: pack, each: hourly, duel: duel ? duel.key : "", mine: duel ? duel.mineFull : "", theirs: duel ? duel.theirsFull : "", score: score, act: act, small: small, stage: stageHeight }
    }

    property real reveal: 0
    Component.onCompleted: reveal = 1
    Behavior on reveal { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.page; easing.type: Easing.OutCubic } }
    opacity: reveal

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("You and %1, compared").arg(them)
    Keys.onEscapePressed: view.closeRequested()

    Rectangle {
        anchors.fill: parent
        topLeftRadius: 14
        color: Theme.window
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        // What lies under it is not pointed at either.
        hoverEnabled: true
        onWheel: wheel => wheel.accepted = true
    }

    // ---- Top bar

    Button {
        id: back
        objectName: "compareBack"
        x: stage.x - 12
        y: 12
        variant: "ghost"
        iconName: "arrow-left"
        text: qsTr("Back")
        onClicked: view.closeRequested()
    }
    Row {
        x: view.small ? stage.x : Math.round((view.width - width) / 2)
        y: view.small ? 54 : 12
        spacing: 8

        Select {
            objectName: "comparePack"
            visible: view.packs.length > 1
            width: view.small ? 176 : 212
            popupWidth: 280
            model: view.packs
            textRole: "title"
            currentIndex: Math.max(0, view.packs.findIndex(p => p.key === view.pack))
            Accessible.name: qsTr("What to compare")
            onActivated: index => view.pack = view.packs[index].key
        }
        Segmented {
            objectName: "compareEach"
            visible: view.fair && view.mineThere && view.theirsThere
            value: view.each ? "each" : "all"
            options: [
                { value: "all", label: qsTr("In total") },
                { value: "each", label: qsTr("For every hour") }
            ]
            onPicked: v => view.each = v === "each"
        }
    }

    // ---- Every number, under the two

    Flickable {
        id: list
        objectName: "compareList"
        y: stage.y + stage.height + 8
        width: view.width
        height: Math.max(0, view.height - y)
        contentHeight: tape.height + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        visible: view.rows.length > 0

        SmoothWheel { id: wheel; flickable: list }
        ScrollBar.vertical: ScrollBar {}

        function show(item) {
            const y = item.mapToItem(tape, 0, 0).y
            const goal = y < contentY + 20 ? y - 60 : y + item.height > contentY + height - 24 ? y + item.height - height + 40 : contentY
            contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height), goal))
        }

        Column {
            id: tape
            objectName: "compareTape"
            x: Math.round((view.width - width) / 2)
            width: view.across
            topPadding: 16
            spacing: 30
            activeFocusOnTab: true
            readonly property bool padArrows: true

            Accessible.role: Accessible.List
            Accessible.name: qsTr("All statistics compared")

            // Everything that can be brought up, where it is. The arrow keys go to what lies nearest that way.
            property var places: ({})
            function go(dx, dy, event) {
                const from = places[view.duel ? view.duel.key : ""]
                if (!from)
                    return
                const at = from.mapToItem(tape, from.width / 2, from.height / 2)
                let best = ""
                let least = Infinity
                for (const row of view.rows) {
                    const to = places[row.key]
                    if (!to || to === from)
                        continue
                    const p = to.mapToItem(tape, to.width / 2, to.height / 2)
                    const along = dx !== 0 ? (p.x - at.x) * dx : (p.y - at.y) * dy
                    const beside = dx !== 0 ? Math.abs(p.y - at.y) : Math.abs(p.x - at.x)
                    if (along < 6 || dx !== 0 && beside > 40)
                        continue
                    const far = dx !== 0 ? along + beside * 4 : along * 4 + beside
                    if (far < least) {
                        least = far
                        best = row.key
                    }
                }
                event.accepted = best.length > 0
                if (best.length > 0)
                    view.pick(best, true)
            }
            Keys.onUpPressed: event => go(0, -1, event)
            Keys.onDownPressed: event => go(0, 1, event)
            Keys.onLeftPressed: event => go(-1, 0, event)
            Keys.onRightPressed: event => go(1, 0, event)

            Label {
                id: scoreLine
                objectName: "compareScore"
                width: parent.width
                visible: view.mineThere && view.theirsThere && view.score.me + view.score.them > 0
                text: qsTr("You are ahead in %1, %2 in %3.").arg(view.score.me).arg(view.them).arg(view.score.them)
                role: "heading"
                Accessible.role: Accessible.Heading
            }

            Repeater {
                // By how many, not by what: a tile stays the same tile when what it says changes, and its bar moves there.
                model: view.chapters.length

                Column {
                    id: chapter
                    required property int index
                    readonly property var part: view.chapters[index] || ({ name: "", rows: [] })
                    readonly property bool yearly: part.rows.length > 0 && part.rows[0].year === true
                    width: tape.width
                    spacing: 12
                    // The hours stand between the two already; their tile leads the first chapter.
                    Label {
                        width: parent.width
                        visible: text.length > 0
                        text: chapter.part.name
                        role: "heading"
                        font.pixelSize: 17
                        Accessible.role: Accessible.Heading
                    }
                    Grid {
                        id: grid
                        visible: !chapter.yearly
                        width: parent.width
                        columns: width >= 1000 ? 4 : width >= 700 ? 3 : 2
                        spacing: 12

                        Repeater {
                            model: chapter.yearly ? 0 : chapter.part.rows.length

                            CompareTile {
                                id: one
                                required property int index
                                readonly property string key: about.key || ""
                                objectName: "compare-" + key
                                width: about.kind === "hours" ? grid.width : Math.floor((grid.width - (grid.columns - 1) * grid.spacing) / grid.columns)
                                about: chapter.part.rows[index] || ({})
                                them: view.them
                                myInk: view.mineInk
                                theirInk: view.theirInk
                                picked: view.duel !== null && view.duel.key === key
                                ringed: picked && tape.activeFocus
                                onKeyChanged: tape.places[key] = one
                                Component.onCompleted: tape.places[key] = one
                                onRingedChanged: if (ringed) list.show(one)
                                // The page going by under a pointer that stands still points at nothing.
                                onPointed: if (!list.moving && !wheel.gliding) linger.over(key)
                                onPressed: view.pick(key, false)
                            }
                        }
                    }
                    Loader {
                        active: chapter.yearly
                        visible: active
                        width: parent.width
                        sourceComponent: CompareYears {
                            rows: chapter.part.rows
                            them: view.them
                            myInk: view.mineInk
                            theirInk: view.theirInk
                            pickedKey: view.duel ? view.duel.key : ""
                            focused: tape.activeFocus
                            places: tape.places
                            onShowRequested: item => list.show(item)
                            onPointed: key => { if (!list.moving && !wheel.gliding) linger.over(key) }
                            onPressed: key => view.pick(key, false)
                        }
                    }
                }
            }
            Label {
                width: parent.width
                text: qsTr("Statistics that either of you hides from friends aren't shown.")
                color: Theme.textDim
            }
        }
        Timer {
            id: linger
            property string key: ""
            function over(key) {
                linger.key = key
                restart()
            }
            interval: 180
            onTriggered: view.pick(key, false)
        }
    }

    // The tiles go out softly under the picture.
    Rectangle {
        y: list.y
        width: parent.width - 12
        height: 16
        visible: list.contentY > 0
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.window }
            GradientStop { position: 1; color: Theme.alpha(Theme.window, 0) }
        }
    }

    // ---- The two

    Item {
        id: stage
        objectName: "compareStage"
        x: Math.round((view.width - width) / 2)
        y: view.barHeight - 6
        width: view.across
        height: view.stageHeight

        readonly property string myPack: view.pack.length > 0 ? view.pack : view.me && (view.me.packs || []).length > 0 ? view.me.packs[0].key : ""
        readonly property string theirPack: view.pack.length > 0 ? view.pack : view.other && (view.other.packs || []).length > 0 ? view.other.packs[0].key : ""
        readonly property bool shared: myPack === theirPack && myPack.length > 0
        readonly property int side: Math.round(Math.min(360, width * (view.small ? 0.34 : 0.32)))
        readonly property int middle: width - 2 * side

        function picture(key, uuid) {
            const about = key.length > 0 && People.revision >= 0 ? People.pack(key) : ({})
            const known = about.state === "ready"
            return known && String(about.picture || "").length > 0 ? String(about.picture) : Scenes.picture(Scenes.suited(known ? key : uuid, known ? about.title || "" : ""))
        }

        // One picture where they play the same, and each their own otherwise.
        Item {
            id: backdrop
            y: view.over
            width: parent.width
            height: parent.height - y

            HomeArt {
                width: stage.shared ? parent.width : Math.round(parent.width / 2) + Theme.radiusXl
                height: parent.height
                source: stage.picture(stage.myPack, People.myId)
                radius: Theme.radiusXl
                zoom: 1
                scrim: 0
                side: 0
            }
            HomeArt {
                visible: !stage.shared
                x: Math.round(parent.width / 2) - Theme.radiusXl
                width: parent.width - x
                height: parent.height
                source: visible && view.page ? stage.picture(stage.theirPack, view.page.personId) : ""
                radius: Theme.radiusXl
                zoom: 1
                scrim: 0
                side: 0
            }
            // The dark between them, where the numbers are; it covers where the two pictures meet.
            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusXl
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.12) }
                    GradientStop { position: 0.2; color: Theme.alpha(Theme.obsidian, 0.3) }
                    GradientStop { position: 0.38; color: Theme.alpha(Theme.obsidian, 0.9) }
                    GradientStop { position: 0.45; color: Theme.obsidian }
                    GradientStop { position: 0.55; color: Theme.obsidian }
                    GradientStop { position: 0.62; color: Theme.alpha(Theme.obsidian, 0.9) }
                    GradientStop { position: 0.8; color: Theme.alpha(Theme.obsidian, 0.3) }
                    GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.12) }
                }
            }
        }
        CompareFigure {
            id: mineFigure
            // To the very edge of the picture: open wings reach that far.
            x: 1
            width: stage.side + 2 * Math.round(stage.width * 0.015) - 2
            height: stage.height - 1
            uuid: People.myId
            name: People.myName
            act: view.act
        }
        CompareFigure {
            id: theirFigure
            first: false
            x: stage.width - width - mineFigure.x
            width: mineFigure.width
            height: stage.height - 1
            uuid: view.page ? view.page.personId : ""
            name: view.them
            act: view.act
        }
        // Open wings reach into the lower corners, which are round.
        Item {
            width: parent.width
            height: Theme.radiusXl
            y: parent.height - height
            visible: view.act === "wings"
            clip: true
            Rectangle {
                x: -border.width
                y: parent.height - height + border.width
                width: parent.width + 2 * border.width
                height: 120
                radius: Theme.radiusXl + border.width
                color: "transparent"
                border.width: 30
                border.color: Theme.window
            }
        }
        Rectangle {
            anchors.fill: backdrop
            radius: Theme.radiusXl
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0) }
                GradientStop { position: 0.55; color: Theme.alpha(Theme.obsidian, 0) }
                GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.9) }
            }
            border.width: 1
            border.color: Theme.onArtRim
        }

        // Both names are one size: as large as the longer one can be.
        Repeater {
            id: names
            readonly property real fit: count < 2 ? 1 : Math.min(itemAt(0)?.fit ?? 1, itemAt(1)?.fit ?? 1)
            model: [
                { left: true, name: People.myName || qsTr("You"), hours: view.me && view.me.hours ? view.me.hours : null },
                { left: false, name: view.them, hours: view.other && view.other.hours ? view.other.hours : null }
            ]

            Column {
                id: who
                required property var modelData
                readonly property int most: view.small ? 26 : 38
                readonly property real fit: Math.min(1, width / Math.max(1, whole.advanceWidth + 4))
                x: modelData.left ? 24 : stage.width - width - 24
                y: stage.height - height - 18
                width: stage.side + (view.small ? 10 : 20)
                spacing: 0

                TextMetrics {
                    id: whole
                    font.family: Theme.fontDisplay
                    font.letterSpacing: whoName.font.letterSpacing
                    font.pixelSize: who.most
                    text: who.modelData.name
                }
                Label {
                    id: whoName
                    width: parent.width
                    horizontalAlignment: who.modelData.left ? Text.AlignLeft : Text.AlignRight
                    text: who.modelData.name
                    role: "display"
                    font.capitalization: Font.MixedCase
                    font.pixelSize: Math.max(13, Math.floor(who.most * names.fit))
                    color: Theme.onArt
                    Accessible.role: Accessible.Heading
                }
                Label {
                    width: parent.width
                    visible: who.modelData.hours !== null
                    horizontalAlignment: who.modelData.left ? Text.AlignLeft : Text.AlignRight
                    text: !visible ? "" : who.modelData.hours.since > 0 && !view.small && !PeopleWords.split(who.modelData.hours) ? qsTr("%1 since %2").arg(PeopleWords.hoursLong(who.modelData.hours.total)).arg(PeopleWords.month(who.modelData.hours.since))
                                                                   : PeopleWords.hoursLong(who.modelData.hours.total)
                    color: Theme.onArtMuted
                }
            }
        }

        // ---- The one number that is looked at

        Column {
            id: headline
            visible: view.duel !== null
            anchors.horizontalCenter: parent.horizontalCenter
            y: view.over + Math.max(12, Math.round((stage.height - view.over - height) / 2) - (view.small ? 20 : 8))
            width: stage.middle + (view.small ? 0 : 40)
            spacing: 0

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: view.duel ? view.hourly && view.duel.kind === "count" && !view.duel.rare ? qsTr("%1, for every hour").arg(view.duel.name) : view.duel.name : ""
                role: "heading"
                font.pixelSize: view.small ? 14 : 17
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 11
                color: Theme.onArt
            }
            Item {
                id: numbers
                width: parent.width
                height: view.small ? 60 : 92
                readonly property int between: view.small ? 18 : 36
                readonly property real room: (width - between) / 2
                readonly property string mine: view.duel ? view.duel.mineFull : ""
                readonly property string theirs: view.duel ? view.duel.theirsFull : ""
                readonly property string lead: view.duel ? view.duel.lead : ""
                // Whoever leads is larger, both on one line; a number that is too long for its half makes both smaller.
                readonly property int large: view.small ? 40 : 66
                readonly property int little: view.small ? 30 : 46
                readonly property real fit: Math.min(1, room * 0.9 / Math.max(1, mineSize.advanceWidth * mineAt / 100), room * 0.9 / Math.max(1, theirSize.advanceWidth * theirAt / 100))
                readonly property int mineAt: lead === "them" ? little : lead === "me" ? large : Math.round((large + little) / 2)
                readonly property int theirAt: lead === "me" ? little : lead === "them" ? large : Math.round((large + little) / 2)
                readonly property font measure: Qt.font({ family: Theme.fontDisplay, pixelSize: 100, letterSpacing: 1 })

                TextMetrics { id: mineSize; font: numbers.measure; text: numbers.mine }
                TextMetrics { id: theirSize; font: numbers.measure; text: numbers.theirs }

                component Large: Label {
                    // On one baseline, whatever their sizes.
                    y: numbers.height - (view.small ? 12 : 18) - baselineOffset
                    width: numbers.room
                    role: "hero"
                    font.capitalization: Font.MixedCase
                }
                // With one side only there is one number, in the middle.
                Large {
                    visible: numbers.mine.length > 0
                    width: numbers.theirs.length > 0 ? numbers.room : numbers.width
                    horizontalAlignment: numbers.theirs.length > 0 ? Text.AlignRight : Text.AlignHCenter
                    text: numbers.mine
                    font.pixelSize: Math.max(15, Math.floor(numbers.mineAt * numbers.fit))
                    color: numbers.lead === "them" ? Theme.alpha(Theme.onArt, 0.56) : Theme.onArt
                }
                Large {
                    visible: numbers.theirs.length > 0
                    width: numbers.mine.length > 0 ? numbers.room : numbers.width
                    x: numbers.width - width
                    horizontalAlignment: numbers.mine.length > 0 ? Text.AlignLeft : Text.AlignHCenter
                    text: numbers.theirs
                    font.pixelSize: Math.max(15, Math.floor(numbers.theirAt * numbers.fit))
                    color: numbers.lead === "me" ? Theme.alpha(Theme.onArt, 0.56) : Theme.onArt
                }
            }
            Label {
                id: saying
                readonly property string says: Compare.sentence(view.duel, view.them)
                x: Math.round((parent.width - width) / 2)
                width: Math.min(parent.width, stage.middle - 28)
                horizontalAlignment: Text.AlignHCenter
                visible: text.length > 0
                text: says || view.missing
                font.pixelSize: view.small ? 13 : 15
                color: Theme.onArt
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
            Label {
                width: parent.width
                topPadding: 4
                horizontalAlignment: Text.AlignHCenter
                visible: text.length > 0 && !(view.small && view.missing.length === 0)
                text: view.missing.length === 0 ? Compare.gap(view.duel) : saying.says.length > 0 ? view.missing : ""
                color: Theme.onArtMuted
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
            Item { width: 1; height: 14; visible: choose.visible }
            Button {
                id: choose
                objectName: "compareChoose"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: view.choosing
                variant: "primary"
                text: qsTr("Choose who sees this")
                onClicked: view.page.openPrivacy()
            }
        }
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.round((stage.height + view.over - height) / 2)
            width: stage.middle
            spacing: 12
            visible: !view.other

            Spinner {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !view.answer.state || view.answer.state === "loading"
                size: 24
                running: visible
                Accessible.name: qsTr("Loading both profiles")
            }
            Label {
                width: parent.width
                visible: view.answer.state === "offline" || view.answer.state === "failed" || view.answer.state === "off"
                horizontalAlignment: Text.AlignHCenter
                text: view.answer.state === "off" ? qsTr("You can't compare with each other anymore.") : view.answer.state === "offline" ? qsTr("Portal can't be reached right now.") : (view.answer.message || "")
                color: Theme.onArt
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Button {
                objectName: "compareAgain"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: view.answer.state === "offline" || view.answer.state === "failed"
                onArt: true
                text: qsTr("Try again")
                onClicked: People.refresh(view.page.personId)
            }
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.round((stage.height + view.over - height) / 2)
            width: stage.middle
            visible: view.other !== null && view.rows.length === 0
            horizontalAlignment: Text.AlignHCenter
            text: view.missing.length > 0 ? view.missing : qsTr("There is nothing to compare here yet.")
            color: Theme.onArt
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }
}

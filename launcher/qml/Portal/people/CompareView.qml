import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords
import "Compare.js" as Compare

// Two players, one against the other. They stand at the two sides, turned to each other, whoever leads in the brighter
// light, and between them is every number both let the other see. The one that is looked at is the duel at the top: both
// numbers large, what they are to each other in a sentence, and the two act it out where they can. For every hour played
// makes forty hours a match for four thousand.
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
    // Which way it leans and how far, -1 to 1. The light goes there.
    readonly property real lean: Compare.lean(duel)
    readonly property var duel: rows.length > 0 ? rows[at] : null

    // Why a side is empty. Yours is yours to change, so the way there is here.
    readonly property bool untold: People.life.tell === true
    readonly property bool mineOff: People.life.kept === false
    readonly property bool mineHidden: People.mine.state === "ready" && (People.mine.who || {}).stats === "nobody"
    readonly property bool mineThere: !!me && !!me.stats
    readonly property bool theirsThere: !!other && !!other.stats
    readonly property bool choosing: other !== null && !mineThere && !mineOff && (untold || mineHidden)
    readonly property string missing: !other ? ""
        : !mineThere ? (mineOff ? qsTr("Your play statistics are not kept with your account, so there is nothing to put against theirs.")
            : untold ? qsTr("Your side is empty because you have not said yet who may see your profile.")
            : mineHidden ? qsTr("You keep your statistics to yourself, so only %1's are here.").arg(them)
            : qsTr("Your numbers are on their way to your account. They will be here the next time you look."))
        : !theirsThere ? qsTr("%1 shows no statistics yet.").arg(them) : ""

    readonly property bool low: width < 840
    readonly property int gutter: 28
    // The number of whoever is behind: there to read, and never louder than the other.
    readonly property color quiet: Theme.dark ? Theme.textMuted : Theme.textDim
    readonly property int mid: Math.round(low ? width - 2 * gutter : Math.max(440, Math.min(620, width * 0.47)))
    readonly property int side: Math.round(low ? width * 0.25 : (width - mid) / 2)
    readonly property int stageHeight: low ? 240 : height

    // What the figures do for it. Not for ever: a walk that never ends is not looked at, and costs.
    property string act: ""
    function play() {
        const next = duel ? duel.act || "" : ""
        const moves = next === "walk" || next === "jump"
        // Sitting and wings are how somebody is, and stay as long as their number does.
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
        return { state: answer.state, rows: rows.length, pack: pack, each: hourly, duel: duel ? duel.key : "", mine: duel ? duel.mineFull : "", theirs: duel ? duel.theirsFull : "", score: score, act: act, low: low }
    }

    property real reveal: 0
    property real grow: 0
    Component.onCompleted: {
        reveal = 1
        grow = 1
    }
    Behavior on reveal { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.page; easing.type: Easing.OutCubic } }
    Behavior on grow { enabled: !Theme.reduceMotion; NumberAnimation { duration: 620; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized } }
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

    // ---- The two

    // One light for both: it stands over whoever has more, as far over as they are ahead, and between them when they are even.
    Item {
        id: lamp
        readonly property real over: view.lean
        readonly property color tint: Theme.mix(mineFigure.keyLight, theirFigure.keyLight, (over + 1) / 2)
        width: Math.round(Math.max(520, view.width * 0.62))
        height: view.stageHeight
        x: view.width / 2 - width / 2 + over * (view.width / 2 - view.side / 2)
        Behavior on x { enabled: !Theme.reduceMotion; NumberAnimation { duration: 520; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized } }

        ProfileGlow {
            anchors.fill: parent
            ends: true
            keyLight: lamp.tint
            fillLight: lamp.tint
            // On a light page it takes more to see where it stands.
            amount: Theme.dark ? 0.7 : 1.8
        }
    }
    CompareFigure {
        id: mineFigure
        width: Math.min(view.width, Math.round(view.side * 1.7))
        height: view.stageHeight
        headroom: view.low ? 60 : 176
        stand: view.side + (view.low ? 0 : 14)
        uuid: People.myId
        name: People.myName
        act: view.act
        strength: 1 - 0.55 * Math.max(0, view.lean)
    }
    CompareFigure {
        id: theirFigure
        first: false
        x: view.width - width
        width: mineFigure.width
        height: view.stageHeight
        headroom: mineFigure.headroom
        stand: mineFigure.stand
        uuid: view.page ? view.page.personId : ""
        name: view.them
        act: view.act
        strength: 1 - 0.55 * Math.max(0, -view.lean)
        apartFrom: mineFigure.tone
    }
    ShaderEffect {
        anchors.fill: parent
        property real amount: Theme.dark ? 0.014 : 0.02
        property vector2d size: Qt.vector2d(width, height)
        fragmentShader: "../shaders/grain.frag.qsb"
    }

    // Both names are one size: as large as the longer one can be.
    Repeater {
        id: names
        readonly property real fit: count < 2 ? 1 : Math.min(itemAt(0)?.fit ?? 1, itemAt(1)?.fit ?? 1)
        model: [
            { left: true, name: People.myName || qsTr("You"), n: view.score.me, hours: view.rows.length > 0 && view.rows[0].key === "hours" ? view.rows[0].me : null },
            { left: false, name: view.them, n: view.score.them, hours: view.rows.length > 0 && view.rows[0].key === "hours" ? view.rows[0].them : null }
        ]

        Item {
            id: who
            required property var modelData
            x: modelData.left ? view.gutter : view.width - width - view.gutter
            y: view.low ? view.stageHeight + 4 : 66
            width: view.low ? Math.round((view.width - 2 * view.gutter - 24) / 2) : view.side - view.gutter - 6
            height: view.low ? 32 : 100

            readonly property real fit: Math.min(1, (view.low ? width - 24 - whoHours.implicitWidth - whoAhead.implicitWidth : width) / Math.max(1, whole.advanceWidth + 2))
            TextMetrics {
                id: whole
                font.family: whoName.font.family
                font.weight: whoName.font.weight
                font.letterSpacing: whoName.font.letterSpacing
                font.capitalization: whoName.font.capitalization
                font.pixelSize: view.low ? 24 : 42
                text: who.modelData.name
            }

            // One under the other; where there is little height, side by side from the outer edge inwards.
            function after(item, own) {
                return modelData.left ? item.x + item.width + 12 : item.x - 12 - own.width
            }
            Label {
                id: whoName
                x: who.modelData.left ? 0 : who.width - width
                height: view.low ? 30 : 48
                verticalAlignment: Text.AlignBottom
                text: who.modelData.name
                role: "display"
                font.pixelSize: Math.max(13, Math.floor((view.low ? 24 : 42) * names.fit))
                Accessible.role: Accessible.Heading
            }
            Label {
                id: whoHours
                x: view.low ? who.after(whoName, whoHours) : who.modelData.left ? 0 : who.width - width
                y: view.low ? 12 : 52
                visible: who.modelData.hours !== null
                text: visible ? PeopleWords.hoursLong(who.modelData.hours) : ""
                role: view.low ? "strong" : "title"
                color: Theme.mix(who.modelData.left ? mineFigure.tone : theirFigure.tone, Theme.text, 0.2)
            }
            Label {
                id: whoAhead
                x: view.low ? who.after(whoHours, whoAhead) : who.modelData.left ? 0 : who.width - width
                y: view.low ? 12 : 75
                visible: view.mineThere && view.theirsThere && who.modelData.n > 0
                text: visible ? qsTr("Ahead in %1").arg(who.modelData.n) : ""
                color: Theme.textMuted
            }
        }
    }

    // Above a list the floor ends before it, softly.
    Rectangle {
        visible: view.low
        y: view.stageHeight - height
        width: parent.width
        height: 72
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.window, 0) }
            GradientStop { position: 1; color: Theme.window }
        }
    }

    // ---- Top bar

    Button {
        id: back
        objectName: "compareBack"
        x: view.gutter - 12
        y: 13
        variant: "ghost"
        iconName: "arrow-left"
        text: qsTr("Back")
        onClicked: view.closeRequested()
    }
    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 13
        spacing: 8

        Select {
            objectName: "comparePack"
            visible: view.packs.length > 1
            width: view.low ? 176 : 212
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
    Button {
        objectName: "compareStop"
        x: view.width - width - view.gutter + 12
        y: 13
        variant: "ghost"
        text: qsTr("Stop comparing")
        opacity: hovered || activeFocus ? 1 : 0.72
        onClicked: view.page.askStop()
    }

    // ---- The duel

    Item {
        id: headline
        // Where there is little height and a choice to make, why it is needed comes before what the number says.
        readonly property string says: view.low && view.choosing ? "" : Compare.sentence(view.duel, view.them)
        x: view.low ? view.side : (view.width - width) / 2
        y: 66
        width: view.low ? view.width - 2 * view.side : view.mid
        height: view.low ? view.stageHeight - y : view.choosing ? 216 : 196

        Column {
            width: parent.width
            y: view.low ? 14 : 8
            spacing: 0

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                visible: view.duel !== null
                text: view.duel ? view.hourly && view.duel.kind === "count" && !view.duel.rare ? qsTr("%1, for every hour").arg(view.duel.name) : view.duel.name : ""
                role: "heading"
                font.pixelSize: 17
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 12
            }
            Item {
                id: numbers
                width: parent.width
                height: view.low ? 74 : 94
                visible: view.duel !== null
                readonly property int between: view.low ? 26 : 44
                readonly property real room: (width - between) / 2
                readonly property string mine: view.duel ? view.duel.mineFull : ""
                readonly property string theirs: view.duel ? view.duel.theirsFull : ""
                readonly property string lead: view.duel ? view.duel.lead : ""
                // Whoever leads is larger, both on one line; a number that is too long for its half makes both smaller.
                readonly property int large: view.low ? 46 : 64
                readonly property int small: view.low ? 36 : 48
                readonly property real fit: Math.min(1, room / Math.max(1, mineSize.advanceWidth * mineAt / 100), room / Math.max(1, theirSize.advanceWidth * theirAt / 100))
                readonly property int mineAt: lead === "them" ? small : lead === "me" ? large : Math.round((large + small) / 2)
                readonly property int theirAt: lead === "me" ? small : lead === "them" ? large : Math.round((large + small) / 2)
                readonly property font measure: Qt.font({ family: Theme.fontDisplay, pixelSize: 100, letterSpacing: 1 })

                TextMetrics { id: mineSize; font: numbers.measure; text: numbers.mine }
                TextMetrics { id: theirSize; font: numbers.measure; text: numbers.theirs }

                component Large: Label {
                    // On one baseline, whatever their sizes.
                    y: numbers.height - 16 - baselineOffset
                    width: numbers.room
                    role: "hero"
                    font.capitalization: Font.MixedCase
                    Behavior on color { enabled: !Theme.reduceMotion; ColorAnimation { duration: Theme.normal } }
                }
                Large {
                    horizontalAlignment: Text.AlignRight
                    text: numbers.mine
                    font.pixelSize: Math.max(18, Math.floor(numbers.mineAt * numbers.fit))
                    color: numbers.lead === "them" ? view.quiet : mineFigure.tone
                }
                Large {
                    x: numbers.width - width
                    horizontalAlignment: Text.AlignLeft
                    text: numbers.theirs
                    font.pixelSize: Math.max(18, Math.floor(numbers.theirAt * numbers.fit))
                    color: numbers.lead === "me" ? view.quiet : theirFigure.tone
                }
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                visible: text.length > 0
                text: headline.says || view.missing
                font.pixelSize: 15
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
            Label {
                width: parent.width
                topPadding: 4
                horizontalAlignment: Text.AlignHCenter
                visible: text.length > 0
                text: view.missing.length === 0 ? Compare.gap(view.duel) : headline.says.length > 0 ? view.missing : ""
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
            Item { width: 1; height: 12; visible: choose.visible }
            Button {
                id: choose
                objectName: "compareChoose"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: view.choosing
                text: qsTr("Choose who sees this")
                onClicked: view.page.navigate("person", { id: "me", name: People.myName, edit: true })
            }
        }
    }
    Column {
        anchors.centerIn: parent
        width: Math.min(360, view.mid)
        spacing: 12
        visible: !view.other

        Spinner {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: !view.answer.state || view.answer.state === "loading"
            size: 24
            running: visible
            Accessible.name: qsTr("Getting both sides")
        }
        Label {
            width: parent.width
            visible: view.answer.state === "offline" || view.answer.state === "failed" || view.answer.state === "off"
            horizontalAlignment: Text.AlignHCenter
            text: view.answer.state === "off" ? qsTr("You two no longer compare.") : view.answer.state === "offline" ? qsTr("Portal can't be reached right now.") : (view.answer.message || "")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Button {
            objectName: "compareAgain"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: view.answer.state === "offline" || view.answer.state === "failed"
            text: qsTr("Try again")
            onClicked: People.refresh(view.page.personId)
        }
    }
    Label {
        anchors.centerIn: parent
        width: Math.min(360, view.mid)
        visible: view.other !== null && view.rows.length === 0 && view.missing.length === 0
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("There is nothing to compare here yet.")
        color: Theme.textMuted
        wrapMode: Text.WordWrap
    }

    // ---- Every number

    Flickable {
        id: list
        objectName: "compareList"
        x: Math.round((view.width - width) / 2)
        y: view.low ? view.stageHeight + 46 : headline.y + headline.height + 6
        width: view.mid + 24
        height: Math.max(0, view.height - y)
        contentHeight: tape.height + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        visible: view.rows.length > 0
        layer.enabled: true
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: fade
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1
        }

        SmoothWheel { id: wheel; flickable: list }
        ScrollBar.vertical: ScrollBar {}

        function show(item) {
            const y = item.mapToItem(tape, 0, 0).y
            const goal = y < contentY + 40 ? y - 56 : y + item.height > contentY + height - 48 ? y + item.height - height + 64 : contentY
            contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height), goal))
        }

        Column {
            id: tape
            objectName: "compareTape"
            x: 12
            width: view.mid
            activeFocusOnTab: true
            readonly property bool padArrows: true

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Every number of you two")

            function step(by, event) {
                const next = view.at + by
                event.accepted = next >= 0 && next < view.rows.length
                if (event.accepted)
                    view.pick(view.rows[next].key, true)
            }
            Keys.onUpPressed: event => step(-1, event)
            Keys.onDownPressed: event => step(1, event)

            Repeater {
                // By how many, not by what: a row stays the same row when what it says changes, and its bars move there.
                model: view.chapters.length

                Column {
                    id: chapter
                    required property int index
                    readonly property var part: view.chapters[index] || ({ name: "", rows: [] })
                    width: tape.width

                    Label {
                        width: parent.width
                        topPadding: 18
                        bottomPadding: 8
                        visible: text.length > 0
                        horizontalAlignment: Text.AlignHCenter
                        text: chapter.part.name
                        role: "title"
                        Accessible.role: Accessible.Heading
                    }
                    Repeater {
                        model: chapter.part.rows.length

                        CompareRow {
                            id: one
                            required property int index
                            readonly property string key: about.key || ""
                            objectName: "compare-" + key
                            width: tape.width
                            about: chapter.part.rows[index] || ({})
                            them: view.them
                            myTone: mineFigure.tone
                            theirTone: theirFigure.tone
                            quiet: view.quiet
                            grow: view.grow
                            picked: view.duel !== null && view.duel.key === key
                            ringed: picked && tape.activeFocus
                            onRingedChanged: if (ringed) list.show(one)
                            // The list going by under a pointer that stands still points at nothing.
                            onPointed: if (!list.moving && !wheel.gliding) linger.over(key)
                            onPressed: view.pick(key, false)
                        }
                    }
                }
            }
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
    // The list goes out at its two ends, over whatever light is behind it.
    Rectangle {
        id: fade
        x: list.x
        y: list.y
        width: list.width
        height: list.height
        visible: false
        layer.enabled: true
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 1 - Math.min(1, list.contentY / 24)) }
            GradientStop { position: Math.min(0.4, 24 / Math.max(1, list.height)); color: Theme.obsidian }
            GradientStop { position: Math.max(0.6, 1 - 44 / Math.max(1, list.height)); color: Theme.obsidian }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, Math.max(0, Math.min(1, 1 - (list.contentHeight - list.height - list.contentY) / 24))) }
        }
    }
}

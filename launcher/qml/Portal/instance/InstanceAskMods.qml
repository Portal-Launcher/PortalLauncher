import QtQuick
import Portal
import Portal.Backend
import "../discover/reviews"
import "../discover"

// After an evening of playing, about two things and never the whole list: mods they chose themselves and have not rated.
// The pack has its own two thumbs on this page. It leaves by itself when both are answered. The first answer or "Not now" keeps it away until the game was played on
// another day, a week later at the earliest.
Panel {
    id: ask
    objectName: "askMods"

    property var inst: null
    property var items: []
    property bool playing: false
    // The files are still being read: which mods there are is not known yet.
    property bool reading: false

    readonly property int day: 24 * 3600 * 1000
    // Which two: chosen once, so nothing moves under the pointer when one is answered.
    property var rows: []
    property bool put: false
    readonly property bool answered: rows.length > 0 && Reviews.revision >= 0 && rows.every(r => Reviews.mine(r.hit).answer > 0)

    function waits() { return Library.pref("asked." + inst.instanceId, 0) }
    function choose() {
        if (put || !inst || playing || reading || !Reviews.thumbs || !(inst.lastPlayed > Date.now() - day * 1.5) || waits() > Date.now() - 7 * day || !Library.mayAsk("mods." + inst.instanceId))
            return
        const fits = hit => !(Reviews.mine(hit).answer > 0) && Reviews.played(hit).left === 0
        const mods = items.filter(it => it.kind === "mod" && it.enabled && it.favoriteKey && !(it.neededByCount > 0))
        // How long a mod was played is known once Portal has read which instances have it. Until then it waits, so it never says
        // that there is nothing to ask only because it was early.
        if (mods.length > 0 && !mods.some(it => Reviews.played({ id: it.favoriteKey, type: "mod" }).instances > 0))
            return
        const out = []
        // Other mods another day, and the same two all day.
        const turn = Math.floor(inst.lastPlayed / day)
        for (let i = 0; i < mods.length && out.length < 2; i++) {
            const it = mods[(i + turn * 7) % mods.length]
            const hit = { id: it.favoriteKey, type: "mod" }
            if (!out.some(r => r.hit.id === hit.id) && fits(hit))
                out.push({ hit: hit, name: it.name, icon: String(it.icon) })
        }
        if (out.length === 0)
            return
        rows = out
        put = true
        Library.asked("mods." + inst.instanceId)
    }
    function rest() { Library.setPref("asked." + inst.instanceId, Date.now()) }
    function away() {
        rest()
        put = false
        rows = []
    }
    onItemsChanged: Qt.callLater(choose)
    onPlayingChanged: Qt.callLater(choose)
    onReadingChanged: Qt.callLater(choose)
    Component.onCompleted: Qt.callLater(choose)
    Connections {
        target: Discover
        function onRevisionChanged() { if (!ask.put) Qt.callLater(ask.choose) }
    }
    onInstChanged: {
        put = false
        rows = []
        Qt.callLater(choose)
    }
    // Long enough to choose a word or two; not while somebody is at it.
    onAnsweredChanged: if (answered) leave.restart()
    Timer { id: leave; interval: 9000; onTriggered: if (near.hovered || ask.Window.activeFocusItem && ask.holds(ask.Window.activeFocusItem)) restart(); else if (ask.answered) ask.away() }
    HoverHandler { id: near }
    function holds(item) {
        for (let at = item; at; at = at.parent)
            if (at === ask)
                return true
        return false
    }

    visible: put && !playing
    height: visible ? body.height + 32 : 0

    Column {
        id: body
        x: 16
        y: 16
        width: parent.width - 32
        spacing: 10

        Item {
            width: parent.width
            height: Math.max(words.height, later.height)
            Column {
                id: words
                width: parent.width - later.width - 12
                spacing: 2
                Label { width: parent.width; role: "strong"; text: qsTr("Would you tell a friend to try it?") }
                Label { width: parent.width; role: "small"; color: Theme.textMuted; text: ask.answered ? qsTr("Thank you. Your friends see it beside the mod.") : qsTr("One press each. Friends see your answer beside the mod and on your profile.") }
            }
            Button {
                id: later
                objectName: "askModsLater"
                anchors.right: parent.right
                variant: "ghost"
                size: "sm"
                text: ask.answered ? qsTr("Done") : qsTr("Not now")
                onClicked: ask.away()
            }
        }
        Repeater {
            model: ask.rows
            Item {
                id: line
                required property var modelData
                width: body.width
                height: 40 + (more.visible ? more.height + 8 : 0)
                DiscoverIcon {
                    y: 3
                    size: 34
                    source: line.modelData.icon
                    name: line.modelData.name
                }
                Label {
                    x: 46
                    width: thumbs.x - x - 12
                    height: 40
                    verticalAlignment: Text.AlignVCenter
                    text: line.modelData.name
                    role: "strong"
                }
                RateButtons {
                    id: thumbs
                    anchors.right: parent.right
                    y: 6
                    hit: line.modelData.hit
                    roomy: body.width >= 560
                    onSaid: ask.rest()
                }
                RateWords {
                    id: more
                    x: 46
                    y: 44
                    width: parent.width - x
                    hit: line.modelData.hit
                    onChosenChanged: if (ask.answered) leave.restart()
                }
            }
        }
    }
}

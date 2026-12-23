import QtQuick
import Portal
import Portal.Backend

// Up for a game: what you said, who is in, and which friends said it. Nobody is notified when somebody says it; it is
// here for whoever looks, for 12 hours at most.
Column {
    id: up

    readonly property bool mine: (Friends.myUp.until || 0) > clock.now
    // Whoever is up for the same game as you comes first.
    readonly property var others: {
        const all = Friends.all.filter(f => (f.upUntil || 0) > clock.now && f.presence !== "offline" && f.presence !== "playing")
        return mine ? all.filter(f => sameGame(f)).concat(all.filter(f => !sameGame(f))) : all
    }
    function sameGame(friend) {
        const own = Friends.myUp.game || {}
        const theirs = friend.upWant || {}
        const pack = p => String(p || "").split(":").slice(0, 2).join(":")
        return pack(own.pack).length > 0 ? pack(own.pack) === pack(theirs.pack) : (Friends.myUp.name || "").length > 0 && Friends.myUp.name === friend.upGame
    }
    readonly property var wanted: Friends.myUp.wanted || []

    function clockTime(ms) { return Qt.formatTime(new Date(ms), Qt.locale().timeFormat(Locale.ShortFormat)) }
    function names(people) {
        const all = people.map(p => p.name)
        return all.length === 1 ? all[0] : all.length === 2 ? qsTr("%1 and %2").arg(all[0]).arg(all[1]) : qsTr("%1 and %2 others").arg(all[0]).arg(all.length - 1)
    }

    visible: mine || others.length > 0
    spacing: 10

    Timer {
        id: clock
        property double now: Date.now()
        interval: 60000
        running: up.mine || up.others.length > 0
        repeat: true
        onTriggered: now = Date.now()
    }
    Connections {
        target: Friends
        function onMyUpChanged() { clock.now = Date.now() }
        function onChanged() { clock.now = Date.now() }
    }

    TogetherCard {
        objectName: "myUp"
        visible: up.mine
        width: up.width
        iconName: "hand"
        tone: "accent"
        title: up.wanted.length === 1 ? qsTr("%1 is in").arg(up.wanted[0].name) : up.wanted.length > 1 ? qsTr("%1 are in").arg(up.names(up.wanted))
             : Friends.myUp.name ? qsTr("You are up for %1").arg(Friends.myUp.name) : qsTr("You are up for a game")
        detail: up.wanted.length > 0 ? qsTr("Play, and once you are in your world you can invite them here with one press.") : qsTr("Your friends see it here until %1.").arg(up.clockTime(Friends.myUp.until || 0))

        Button {
            objectName: "upTakeBack"
            size: "sm"
            text: qsTr("Take it back")
            onClicked: Friends.takeUpBack()
        }
    }
    Repeater {
        model: up.others

        TogetherCard {
            id: theirs
            required property var modelData
            readonly property bool said: Friends.told[modelData.userId] === modelData.upUntil
            // Once you are in: whether your own copy of it is here, so the evening doesn't begin with a download.
            readonly property var game: modelData.upWant || {}
            readonly property bool named: String(game.minecraft || "").length > 0
            readonly property var fits: said && named && Library.revision >= 0 ? Together.choices(game).filter(o => o.sure) : []
            readonly property bool canGet: said && named && fits.length === 0 && String(game.pack || "").length > 0
            objectName: "up-" + modelData.userId
            width: up.width
            who: modelData.name
            uuid: modelData.minecraftUuid || modelData.userId
            title: modelData.upGame ? qsTr("%1 is up for %2").arg(modelData.name).arg(modelData.upGame) : qsTr("%1 is up for a game").arg(modelData.name)
            detail: said ? (fits.length > 0 ? qsTr("You're ready, with %1. Their invite shows up here.").arg(fits[0].name)
                            : canGet ? qsTr("They know you are in. You don't have this pack yet.")
                            : qsTr("They know you are in. Their invite shows up here.")) : qsTr("Until %1").arg(up.clockTime(modelData.upUntil))

            Button {
                visible: !theirs.said
                size: "sm"
                variant: "primary"
                iconName: "hand"
                text: qsTr("I'm in")
                onClicked: Friends.sayIn(theirs.modelData.userId)
            }
            Button {
                objectName: "getReady-" + theirs.modelData.userId
                visible: theirs.canGet
                size: "sm"
                variant: "primary"
                iconName: "download"
                text: qsTr("Get it ready")
                tip: qsTr("Opens the pack, so you have it before %1 plays").arg(theirs.modelData.name)
                onClicked: Together.openPack(theirs.game)
            }
        }
    }
}

import QtQuick
import Portal
import Portal.Backend

// Up for a game: what you said, who is in, and which friends said it. Nobody is notified when somebody says it; it is
// here for whoever looks, for 12 hours at most.
Column {
    id: up

    readonly property bool mine: (Friends.myUp.until || 0) > clock.now
    readonly property var others: Friends.all.filter(f => (f.upUntil || 0) > clock.now && f.presence !== "offline" && f.presence !== "playing")
    readonly property var wanted: Friends.myUp.wanted || []
    // Whom you told that you are in, so the button does not ask twice.
    property var told: ({})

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
        detail: up.wanted.length > 0 ? qsTr("They are invited by themselves as soon as you open your world to friends.") : qsTr("Your friends see it here until %1.").arg(up.clockTime(Friends.myUp.until || 0))

        Button {
            objectName: "upTakeBack"
            size: "sm"
            text: qsTr("Take it back")
            onClicked: Friends.sayUp(false)
        }
    }
    Repeater {
        model: up.others

        TogetherCard {
            id: theirs
            required property var modelData
            readonly property bool said: up.told[modelData.userId] === modelData.upUntil
            objectName: "up-" + modelData.userId
            width: up.width
            who: modelData.name
            uuid: modelData.minecraftUuid || modelData.userId
            title: modelData.upGame ? qsTr("%1 is up for %2").arg(modelData.name).arg(modelData.upGame) : qsTr("%1 is up for a game").arg(modelData.name)
            detail: said ? qsTr("They know you are in. Their invite shows up here.") : qsTr("Until %1").arg(up.clockTime(modelData.upUntil))

            Button {
                visible: !theirs.said
                size: "sm"
                variant: "primary"
                iconName: "hand"
                text: qsTr("I'm in")
                onClicked: {
                    const next = Object.assign({}, up.told)
                    next[theirs.modelData.userId] = theirs.modelData.upUntil
                    up.told = next
                    Friends.sayIn(theirs.modelData.userId)
                }
            }
        }
    }
}

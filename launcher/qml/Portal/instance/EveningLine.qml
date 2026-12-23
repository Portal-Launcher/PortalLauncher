import QtQuick
import Portal
import Portal.Backend
import "../stats/StatsWords.js" as Words

// When the evening is over: who was there and how many pictures there are, in one line where the page says when it was
// played. The names and the pictures lead on, and after them comes at most one thing that needs an answer. Gone with the
// next game or at five in the morning (Evenings.after).
Flow {
    id: line

    property var inst: null
    // On a dark picture, as Home's.
    property bool onArt: false
    // Something else asks here already, or a crash comes first: only the facts.
    property bool quiet: false
    // For the pictures and for playing somewhere else than on the page this stands on.
    readonly property var said: inst && Evenings.revision >= 0 && Friends.all !== undefined ? Evenings.after(inst.instanceId) : ({ shown: false, people: [], pictures: [], offer: {} })
    readonly property bool told: said.shown === true
    readonly property var people: said.people
    readonly property int namesShown: people.length + (said.others || 0) > 3 ? Math.min(2, people.length) : people.length
    readonly property int more: people.length - namesShown + (said.others || 0)
    readonly property var offer: told && !quiet ? said.offer : ({})
    readonly property color ink: onArt ? Theme.onArt : Theme.text
    readonly property color inkMuted: onArt ? Theme.onArtMuted : Theme.textMuted

    function take() {
        const it = offer
        if (it.kind === "send")
            SharedWorlds.again(it.world)
        else if (it.kind === "add")
            Friends.add(it.name, it.id)
        else if (it.kind === "keep")
            ShareFlow.keepGoing(inst.instanceId, { folder: it.folder, name: it.world, size: 0 })
        Evenings.answered(it)
    }

    objectName: "eveningLine"
    visible: told
    spacing: 6
    Accessible.role: Accessible.Grouping
    Accessible.name: told ? qsTr("Played with %1").arg(Words.named(people.map(p => p.name), said.others || 0)) : ""

    // A word of the line that leads somewhere.
    component Way: Item {
        id: way
        property string text: ""
        property real leftSpace: 0
        signal pressed()
        width: leftSpace + words.implicitWidth
        height: 28
        activeFocusOnTab: true
        Keys.onReturnPressed: pressed()
        Keys.onEnterPressed: pressed()
        Keys.onSpacePressed: pressed()
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: pressed()

        Label {
            id: words
            x: way.leftSpace
            anchors.verticalCenter: parent.verticalCenter
            text: way.text
            role: "strong"
            color: line.ink
            font.underline: over.hovered
        }
        HoverHandler {
            id: over
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler { onTapped: way.pressed() }
        FocusRing {
            visible: way.activeFocus
            ringRadius: Theme.radiusSm
        }
    }
    component Plain: Label {
        height: 28
        verticalAlignment: Text.AlignVCenter
        color: line.inkMuted
    }

    Icon {
        name: "users"
        size: 16
        height: 28
        color: line.inkMuted
    }
    Plain { text: qsTr("With") }
    Repeater {
        model: line.namesShown

        Way {
            required property int index
            readonly property var who: line.people[index] || ({ id: "", name: "" })
            objectName: "eveningPerson-" + index
            text: who.name + (index < line.namesShown - 1 ? "," : "")
            Accessible.name: who.name
            onPressed: People.open(who.id, who.name)
        }
    }
    Plain {
        visible: line.more > 0
        text: qsTr("and %1 more").arg(Words.whole(line.more))
    }
    Way {
        objectName: "eveningPictures"
        visible: line.said.pictures.length > 0
        leftSpace: 8
        text: qsTr("%Ln pictures", "", line.said.pictures.length)
        onPressed: App.navigateRequested("instance", { id: line.inst.instanceId, tab: "screenshots", shots: line.said.pictures, shot: line.said.pictures[line.said.pictures.length - 1] })
    }

    // The one thing that needs an answer.
    Plain {
        visible: line.offer.kind === "send"
        leftPadding: 8
        text: visible ? qsTr("%1 is still only on this PC.").arg(line.offer.name) : ""
    }
    Button {
        objectName: "eveningOffer"
        visible: (line.offer.kind || "").length > 0
        size: "sm"
        onArt: line.onArt
        iconName: line.offer.kind === "send" ? "send" : line.offer.kind === "add" ? "user-plus" : "repeat"
        text: line.offer.kind === "send" ? qsTr("Send it now") : line.offer.kind === "add" ? qsTr("Add %1").arg(line.offer.name)
            : line.offer.kind === "keep" ? qsTr("Keep %1 going together").arg(line.offer.world) : ""
        tip: line.offer.kind === "add" ? qsTr("You have played together on %Ln evenings", "", line.offer.evenings)
           : line.offer.kind === "keep" ? qsTr("%1 can then play in this world when you are not there").arg(line.offer.name) : ""
        onClicked: line.take()
    }
    IconButton {
        objectName: "eveningNotNow"
        visible: (line.offer.kind || "").length > 0
        extent: 28
        onImage: line.onArt
        iconName: "x"
        tip: qsTr("Not now")
        onClicked: Evenings.answered(line.offer)
    }
}

import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// A pack somebody plays: the picture its makers gave it, its name and their hours in it, where they show hours. One
// without a picture stands in one of Portal's own places.
Item {
    id: card

    property var pack: ({})            // { key, seconds? }
    property bool pinned: false

    signal opened()

    readonly property var about: pack.key && People.revision >= 0 ? People.pack(pack.key) : ({})
    readonly property bool known: about.state === "ready"
    readonly property bool lit: hover.hovered || card.activeFocus

    implicitHeight: art.height + 52
    activeFocusOnTab: known

    Accessible.role: known ? Accessible.Button : Accessible.StaticText
    Accessible.name: title.text
    Accessible.description: hours.text
    Accessible.onPressAction: open()
    Keys.onReturnPressed: open()
    Keys.onEnterPressed: open()
    Keys.onSpacePressed: open()
    function open() {
        if (known)
            card.opened()
    }

    HoverHandler {
        id: hover
        enabled: card.known
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        enabled: card.known
        onTapped: card.open()
    }
    Cover {
        id: art
        width: parent.width
        height: Math.round(width * 0.56)
        source: card.about.state === "loading" || !card.pack.key ? ""
              : String(card.about.picture || "").length > 0 ? card.about.picture : Scenes.picture(Scenes.suited(card.pack.key, card.about.title || ""))
        radius: Theme.radiusLg
        placeholder: Theme.raised
        decodeSize: Qt.size(800, 450)
        zoom: card.lit && !Theme.reduceMotion ? 1.04 : 1
        Behavior on zoom { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }
    Rectangle {
        anchors.fill: art
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: card.lit ? Theme.onArtLineStrong : Theme.onArtRim
        FocusRing {
            visible: card.activeFocus
            ringRadius: Theme.radiusLg
        }
    }
    Label {
        id: title
        y: art.height + 9
        width: parent.width
        text: card.known ? card.about.title : card.about.state === "loading" ? " " : qsTr("A pack no longer listed")
        role: "title"
        color: card.known ? Theme.text : Theme.textMuted
    }
    Label {
        id: hours
        y: art.height + 30
        width: parent.width
        text: {
            const played = card.pack.seconds > 0 ? PeopleWords.hoursLong(card.pack.seconds) : ""
            return !card.pinned ? played : played.length > 0 ? qsTr("%1, shown first").arg(played) : qsTr("Shown first")
        }
        tabular: true
        color: Theme.textMuted
    }
}

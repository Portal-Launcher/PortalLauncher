import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "WorldWords.js" as Words

// A world friends keep going together: whose it is right now, who played last, who has it, and the one thing to do
// next. Stands among the worlds of an instance and on the Friends page.
Item {
    id: card

    property string worldId: ""

    readonly property var world: SharedWorlds.revision >= 0 ? SharedWorlds.world(worldId) : ({})
    readonly property bool there: world.id !== undefined
    readonly property string step: there ? world.state : ""
    readonly property string tone: there ? Words.tone(world) : ""
    readonly property bool hot: hover.hovered || Pad.within(card) || card.activeFocus
    readonly property var next: there ? Words.action(world, now) : null
    readonly property bool giving: there && world.givingTo.length > 0
    readonly property bool moving: giving || step === "getting" || step === "saving" || step === "starting"
    // Going on without somebody's evening is possible from a certain moment on.
    property real now: Date.now()

    Timer {
        interval: 30000
        repeat: true
        running: card.visible && (card.step === "missing" || card.step === "left")
        triggeredOnStart: true
        onTriggered: card.now = Date.now()
    }

    implicitHeight: 132
    visible: there
    activeFocusOnTab: true

    Accessible.role: Accessible.Grouping
    Accessible.name: there ? world.name : ""
    Accessible.description: stateLine.text + ". " + detailLine.text
    Accessible.onPressAction: ShareFlow.showWorld(worldId)

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            ShareFlow.showWorld(card.worldId)
            event.accepted = true
        }
    }

    HoverHandler {
        id: hover
    }
    TapHandler {
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: ShareFlow.showWorld(card.worldId)
    }

    Panel {
        id: plate
        anchors.fill: parent
        interactive: true
        hovered: card.hot

        FocusRing {
            visible: card.activeFocus
            anchors.margins: 1
            ringRadius: Theme.radiusLg - 4
        }
    }

    Rectangle {
        id: tile
        x: 14
        y: 14
        width: 56
        height: 56
        radius: 10
        color: Theme.raised

        Loader {
            anchors.fill: parent
            active: card.there && String(card.world.picture).length === 0
            sourceComponent: PixelGlyph {
                name: card.there ? card.world.name : ""
                cornerRadius: 10
            }
        }
        // The picture Minecraft took of it, from the newest evening that is here.
        Cover {
            anchors.fill: parent
            radius: 10
            visible: card.there && String(card.world.picture).length > 0
            source: card.there ? card.world.picture : ""
            pixelated: true
            decodeSize: Qt.size(384, 216)
        }
    }

    Label {
        x: 84
        y: 14
        width: parent.width - x - 14
        text: card.there ? card.world.name : ""
        role: "title"
    }
    Label {
        id: stateLine
        objectName: "sharedWorldState-" + card.worldId
        x: 84
        y: 37
        width: parent.width - x - 14
        text: card.there ? Words.state(card.world) : ""
        role: "small"
        font.weight: Font.Medium
        color: card.tone === "good" ? Theme.positive : card.tone === "busy" ? Theme.accentText : card.tone === "warn" ? Theme.warning : Theme.textMuted

        HoverHandler {
            id: stateHover
            enabled: stateLine.truncated
        }
        Tip {
            text: stateLine.text
            shown: stateHover.hovered
        }
    }
    Label {
        id: detailLine
        x: 84
        y: 56
        width: parent.width - x - 14
        text: card.there ? Words.detail(card.world, card.now, Format.ago) : ""
        role: "small"
        color: card.there && card.world.problem.length > 0 ? Theme.warning : Theme.textDim

        HoverHandler {
            id: detailHover
            enabled: detailLine.truncated
        }
        Tip {
            text: detailLine.text
            shown: detailHover.hovered
        }
    }

    Button {
        id: go
        objectName: "sharedWorldGo-" + card.worldId
        visible: card.next !== null
        x: 14
        y: 86
        size: "sm"
        iconName: card.next ? card.next.icon : ""
        text: card.next ? card.next.text : ""
        onClicked: ShareFlow.actOnWorld(card.worldId, card.next.key)
    }

    // Everybody in it. A dot on whoever has it open, and paler whoever has not got the newest evening yet.
    Row {
        id: faces
        readonly property var all: card.there ? card.world.people.filter(p => p.agreed) : []
        readonly property int most: Math.max(1, Math.min(5, Math.floor((more.x - 10 - (go.visible ? go.x + go.width + 10 : 14)) / 26)))
        anchors.right: more.left
        anchors.rightMargin: 8
        anchors.verticalCenter: go.verticalCenter
        spacing: 4

        HoverHandler {
            id: facesHover
        }

        Repeater {
            model: Math.min(faces.all.length, faces.all.length > faces.most ? faces.most - 1 : faces.most)

            FriendAvatar {
                required property int index
                readonly property var person: faces.all[index] ?? null
                size: 22
                name: person ? person.name : ""
                minecraftUuid: person ? person.uuid : ""
                bust: person !== null && person.uuid.length > 0
                presence: person && person.out ? "playing" : ""
                ringColor: plate.color
                opacity: person && person.carries && person.has < card.world.number ? 0.4 : 1
                Behavior on opacity {
                    NumberAnimation { duration: Theme.normal }
                }
            }
        }
        Label {
            visible: faces.all.length > faces.most
            anchors.verticalCenter: parent.verticalCenter
            text: "+" + (faces.all.length - faces.most + 1)
            role: "small"
            tabular: true
            color: Theme.textMuted
        }
    }
    Tip {
        parent: faces
        text: card.there ? Words.copies(card.world) : ""
        shown: facesHover.hovered && text.length > 0
    }

    IconButton {
        id: more
        objectName: "sharedWorldPeople-" + card.worldId
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: go.verticalCenter
        extent: 28
        iconName: "users"
        tip: qsTr("Who is in it, and earlier evenings")
        onClicked: ShareFlow.showWorld(card.worldId)
    }

    ProgressBar {
        visible: card.moving
        x: 14
        width: parent.width - 28
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        implicitHeight: 3
        readonly property real part: !card.there ? 0 : card.giving ? card.world.givingProgress : card.world.progress
        indeterminate: part < 0
        value: Math.max(0, part)
    }
}

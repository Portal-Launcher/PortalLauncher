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

    // As tall as the worlds beside it on an instance's page, and with its picture in the same place. In a narrow
    // column the picture gives way, and the words and what to do stay beside it.
    implicitHeight: 118
    readonly property bool roomy: width >= 460
    readonly property int artWidth: roomy ? 210 : width >= 360 ? 132 : 108
    readonly property int wordsX: artWidth + 18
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

    Rectangle {
        anchors.fill: parent
        anchors.margins: -6
        radius: Theme.radiusLg + 6
        color: card.hot ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }
        FocusRing {
            visible: card.activeFocus
            ringRadius: parent.radius
        }
    }

    // The picture Minecraft took of it, from the newest evening that is here; without one, a painted place.
    Item {
        id: tile
        width: card.artWidth
        height: 118
        readonly property bool pictured: card.there && String(card.world.picture).length > 0

        Loader {
            anchors.fill: parent
            active: card.there && !tile.pictured
            sourceComponent: InstanceArt {
                instance: ({ instanceId: card.worldId, name: card.world.name || "", posterMark: "", cover: "", coverColor: Theme.obsidian })
                zoom: card.hot ? Theme.artZoom : 1

                Behavior on zoom {
                    NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
            }
        }
        Cover {
            anchors.fill: parent
            radius: Theme.radiusLg
            visible: tile.pictured
            source: tile.pictured ? card.world.picture : ""
            pixelated: true
            decodeSize: Qt.size(384, 216)
            zoom: card.hot ? Theme.artZoom : 1

            Behavior on zoom {
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
    }

    Label {
        x: card.wordsX
        y: 4
        width: parent.width - x
        text: card.there ? card.world.name : ""
        role: "title"
    }
    Label {
        id: stateLine
        objectName: "sharedWorldState-" + card.worldId
        x: card.wordsX
        y: 28
        width: parent.width - x
        text: card.there ? Words.state(card.world) : ""
        role: "small"
        font.weight: Font.Medium
        color: card.tone === "good" ? Theme.text : card.tone === "busy" ? Theme.accentText : card.tone === "warn" ? Theme.warning : Theme.textMuted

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
        x: card.wordsX
        y: 48
        width: parent.width - x
        text: card.there ? Words.detail(card.world, card.now, Format.agoInside) : ""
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
        x: card.wordsX
        y: 82
        width: Math.min(implicitWidth, more.x - 8 - x)
        size: "sm"
        iconName: card.next ? card.next.icon : ""
        text: card.next ? card.next.text : ""
        onClicked: ShareFlow.actOnWorld(card.worldId, card.next.key)
    }

    // Everybody in it, paler whoever has not got the newest evening yet.
    Row {
        id: faces
        readonly property var all: card.there ? card.world.people.filter(p => p.agreed) : []
        readonly property int most: Math.max(1, Math.min(5, Math.floor((more.x - 10 - (go.visible ? go.x + go.width + 10 : go.x)) / 28)))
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
                size: 24
                name: person ? person.name : ""
                minecraftUuid: person ? person.uuid : ""
                bust: person !== null && person.uuid.length > 0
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
        anchors.rightMargin: 0
        anchors.verticalCenter: go.verticalCenter
        extent: 28
        iconName: "users"
        tip: qsTr("Who is in it, and earlier evenings")
        onClicked: ShareFlow.showWorld(card.worldId)
    }

    ProgressBar {
        visible: card.moving
        x: card.wordsX
        width: parent.width - x
        y: 72
        implicitHeight: 3
        readonly property real part: !card.there ? 0 : card.giving ? card.world.givingProgress : card.world.progress
        indeterminate: part < 0
        value: Math.max(0, part)
    }
}

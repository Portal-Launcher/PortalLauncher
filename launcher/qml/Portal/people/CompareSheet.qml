import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords
import "Compare.js" as Compare

// Two players on one floor, turned to each other, each in their own light. Between them stands what they have together,
// as one sum; under each stands what that one is. Everything is told by what somebody does for an hour of play, so forty
// hours have as much to say as four thousand, and nothing here is a score.
Dialog {
    id: sheet
    objectName: "compareSheet"

    property var page: null
    property string them
    property string pack: ""           // a pack both play, or "" for everything
    property bool flying: false

    function show() {
        pack = ""
        flying = false
        if (!People.mine.state)
            People.loadMine()
        open()
    }

    readonly property var answer: visible && page && People.revision >= 0 ? People.comparison(page.personId) : ({})
    readonly property var me: answer.me || null
    readonly property var other: answer.them || null
    readonly property var both: me && other ? Compare.packsOfBoth(me, other) : []
    readonly property var story: me && other ? Compare.story(me, other, pack) : null
    readonly property bool untold: People.life.tell === true
    // Nothing of yours is there to stand beside theirs: that is yours to change, so the way there is here.
    readonly property bool mineOff: People.life.kept === false
    readonly property bool mineHidden: People.mine.state === "ready" && (People.mine.who || {}).stats === "nobody"
    readonly property bool mineMissing: story !== null && story.me.length === 0 && !mineOff && (untold || mineHidden)
    // Before both sides have hours to add up, what there is stands there alone, and where the other's would go.
    readonly property var sums: !story ? [] : story.together.length > 0 ? story.together
        : other.hours && !pack ? [{ number: PeopleWords.hours(other.hours.total), label: mineMissing ? qsTr("hours so far, all of them %1's.\nYours go here too.").arg(them) : qsTr("hours so far, all of them %1's").arg(them) }] : []

    title: qsTr("You and %1").arg(them)
    width: Math.min(900, parent ? parent.width - 48 : 900)

    Flow {
        width: parent.width
        spacing: 6
        visible: sheet.both.length > 0

        Button {
            size: "sm"
            variant: sheet.pack.length === 0 ? "secondary" : "ghost"
            text: qsTr("Everything")
            onClicked: sheet.pack = ""
        }
        Repeater {
            model: sheet.both

            Button {
                required property string modelData
                readonly property var about: People.revision >= 0 ? People.pack(modelData) : ({})
                visible: about.state === "ready"
                size: "sm"
                variant: sheet.pack === modelData ? "secondary" : "ghost"
                text: about.title || ""
                onClicked: sheet.pack = modelData
            }
        }
    }

    Item {
        id: stage
        // From one side of the window to the other: the light ends nowhere, it only gets less.
        x: -27
        width: parent.width + 54
        // As tall as the window has room for beside the words.
        height: Math.max(180, Math.min(330, (sheet.parent ? sheet.parent.height : 800) - 480))
        readonly property real stand: Math.round(width * 0.4)

        CompareFigure {
            id: mineFigure
            anchors.fill: parent
            uuid: People.myId
            name: People.myName
            stand: stage.stand
            running: sheet.opened
            wings: sheet.flying
        }
        CompareFigure {
            id: theirFigure
            wings: sheet.flying
            anchors.fill: parent
            first: false
            uuid: sheet.page ? sheet.page.personId : ""
            name: sheet.them
            stand: stage.stand
            running: sheet.opened
        }

        Rectangle {
            width: parent.width
            height: 28
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.surface }
                GradientStop { position: 1; color: Theme.alpha(Theme.surface, 0) }
            }
        }
        Rectangle {
            width: parent.width
            height: 40
            anchors.bottom: parent.bottom
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.alpha(Theme.surface, 0) }
                GradientStop { position: 1; color: Theme.surface }
            }
        }

        ShaderEffect {
            anchors.fill: parent
            property real amount: Theme.dark ? 0.014 : 0.02
            property vector2d size: Qt.vector2d(width, height)
            fragmentShader: "../shaders/grain.frag.qsb"
        }

        // Together: one sum, never two numbers against each other.
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(120, stage.width - 2 * stage.stand + 100)
            spacing: 2

            Spinner {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: sheet.answer.state === "loading"
                size: 22
                running: visible
                Accessible.name: qsTr("Getting both sides")
            }
            Label {
                visible: sheet.answer.state === "offline" || sheet.answer.state === "failed"
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: sheet.answer.state === "offline" ? qsTr("Portal can't be reached right now.") : (sheet.answer.message || "")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Repeater {
                // A low stage holds two sums; a third would run out of it at both ends.
                model: sheet.sums.slice(0, stage.height < 260 ? 2 : 3)

                Column {
                    id: sum
                    required property var modelData
                    required property int index
                    width: parent.width
                    topPadding: index === 0 ? 0 : 12

                    // What the two flew together: both show their wings while it is looked at.
                    readonly property bool wings: modelData.key === "flown"
                    readonly property bool looked: wings && (over.hovered || activeFocus)
                    activeFocusOnTab: wings
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.number + " " + modelData.label
                    onLookedChanged: {
                        if (looked)
                            rest.restart()
                        else if (wings) {
                            rest.stop()
                            sheet.flying = false
                        }
                    }
                    Timer { id: rest; interval: 180; onTriggered: sheet.flying = true }
                    HoverHandler { id: over; enabled: sum.wings }

                    Item {
                        width: parent.width
                        height: 0
                        Item {
                            y: -4
                            width: sum.width
                            height: sum.height - sum.topPadding + 8
                            FocusRing { visible: sum.activeFocus }
                        }
                    }

                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: sum.modelData.number
                        role: sum.index === 0 ? "hero" : "heading"
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 18
                        tabular: true
                    }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: sum.modelData.label
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
            }
        }
    }

    // Each under their own figure, on the same middle.
    Row {
        width: parent.width
        spacing: width - 2 * Math.round(stage.stand - 54)
        bottomPadding: 6

        Repeater {
            model: [
                { left: true, name: qsTr("You"), says: sheet.story ? sheet.story.me : [], sent: sheet.story !== null && sheet.story.meSent },
                { left: false, name: sheet.them, says: sheet.story ? sheet.story.them : [], sent: sheet.story !== null && sheet.story.themSent }
            ]

            Column {
                id: side
                required property var modelData
                readonly property int edge: Text.AlignHCenter
                readonly property color tone: modelData.left ? mineFigure.tone : theirFigure.tone
                width: Math.round(stage.stand - 54)
                spacing: 12

                Label {
                    width: parent.width
                    height: 40
                    horizontalAlignment: side.edge
                    verticalAlignment: Text.AlignBottom
                    text: side.modelData.name
                    role: "display"
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 16
                    Accessible.role: Accessible.Heading
                }
                Repeater {
                    model: side.modelData.says

                    Column {
                        id: one
                        required property var modelData
                        width: side.width
                        spacing: 1
                        Accessible.role: Accessible.StaticText
                        Accessible.name: one.modelData.title + ". " + one.modelData.detail

                        Label { width: parent.width; horizontalAlignment: side.edge; text: one.modelData.title; role: "title"; color: side.tone; wrapMode: Text.WordWrap; elide: Text.ElideNone }
                        Label { width: parent.width; horizontalAlignment: side.edge; visible: text.length > 0; text: one.modelData.detail; color: Theme.textMuted; wrapMode: Text.WordWrap; elide: Text.ElideNone }
                    }
                }
                Label {
                    visible: sheet.story !== null && side.modelData.says.length === 0
                    width: parent.width
                    horizontalAlignment: side.edge
                    text: side.modelData.left && sheet.untold ? qsTr("Your side is empty because you have not said yet who may see your profile.")
                        : side.modelData.sent ? (side.modelData.left ? qsTr("You play a bit of everything.") : qsTr("Plays a bit of everything."))
                        : !side.modelData.left ? qsTr("No statistics to see here yet.")
                        : sheet.mineOff ? qsTr("Your play statistics are not kept with your account, so there is nothing to put beside theirs.")
                        : sheet.mineHidden ? qsTr("You keep your statistics to yourself.") : qsTr("Your numbers are on their way to your account. They will be here the next time you look.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
                Button {
                    objectName: "compareChoose"
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: side.modelData.left && sheet.mineMissing
                    text: qsTr("Choose who sees this")
                    onClicked: {
                        const page = sheet.page
                        sheet.close()
                        page.navigate("person", { id: "me", name: People.myName, edit: true })
                    }
                }
            }
        }
    }

    actions: [
        // At the other end: it is not what somebody means who is done looking.
        Button {
            id: stop
            objectName: "compareStop"
            variant: "ghost"
            text: qsTr("Stop comparing")
            opacity: hovered || activeFocus ? 1 : 0.72
            onClicked: sheet.page.askStop()
        },
        Item {
            width: Math.max(0, sheet.width - 56 - stop.width - done.width - 16 + 12)
            height: 1
        },
        Button {
            id: done
            text: qsTr("Close")
            onClicked: sheet.close()
        }
    ]
}

import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords
import "Compare.js" as Compare

// Two players beside each other: what they did together, and what each of them is. Everything is told by what somebody
// does for an hour of play, so forty hours have as much to say as four thousand, and nothing here is a score.
Dialog {
    id: sheet
    objectName: "compareSheet"

    property var page: null
    property string them
    property string pack: ""           // a pack both play, or "" for everything

    function show() {
        pack = ""
        open()
    }

    readonly property var answer: visible && page && People.revision >= 0 ? People.comparison(page.personId) : ({})
    readonly property var me: answer.me || null
    readonly property var other: answer.them || null
    readonly property var both: me && other ? Compare.packsOfBoth(me, other) : []
    readonly property var story: me && other ? Compare.story(me, other, pack) : null

    title: qsTr("You and %1").arg(them)
    subtitle: ""
    width: Math.min(720, parent ? parent.width - 48 : 720)

    Row {
        visible: sheet.answer.state === "loading"
        spacing: 10
        Spinner { size: 16; running: parent.visible }
        Label { text: qsTr("Getting both sides") ; color: Theme.textMuted }
    }
    Label {
        visible: sheet.answer.state === "offline" || sheet.answer.state === "failed"
        width: parent.width
        text: sheet.answer.state === "offline" ? qsTr("Portal can't be reached right now.") : (sheet.answer.message || "")
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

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

    // Together: one sum, never two numbers against each other.
    Column {
        visible: sheet.story !== null && sheet.story.together.length > 0
        width: parent.width
        spacing: 4
        topPadding: 6

        Label { text: qsTr("Together"); role: "title" }
        Repeater {
            model: sheet.story ? sheet.story.together : []

            Row {
                required property var modelData
                spacing: 8
                Label { id: sum; text: modelData.number; role: "display"; tabular: true; color: sheet.page ? sheet.page.tone : Theme.text }
                Label { anchors.baseline: sum.baseline; text: modelData.label; color: Theme.textMuted }
            }
        }
    }

    Row {
        visible: sheet.story !== null
        width: parent.width
        spacing: 28
        topPadding: 10
        bottomPadding: 6

        Repeater {
            model: sheet.story ? [{ id: People.myId, name: qsTr("You"), says: sheet.story.me }, { id: sheet.page.personId, name: sheet.them, says: sheet.story.them }] : []

            Column {
                id: side
                required property var modelData
                width: (parent.width - 28) / 2
                spacing: 10

                Row {
                    spacing: 10
                    PersonFace { size: 44; uuid: side.modelData.id; name: side.modelData.id === People.myId ? People.myName : side.modelData.name; ringColor: Theme.surface }
                    Label { anchors.verticalCenter: parent.verticalCenter; text: side.modelData.name; role: "heading"; width: Math.min(implicitWidth, side.width - 54) }
                }
                Repeater {
                    model: side.modelData.says

                    Row {
                        required property var modelData
                        width: side.width
                        spacing: 10
                        Icon { y: 2; name: modelData.icon; size: 16; color: sheet.page ? sheet.page.tone : Theme.accentText }
                        Column {
                            width: parent.width - 26
                            Label { width: parent.width; text: modelData.title; role: "strong"; wrapMode: Text.WordWrap; elide: Text.ElideNone }
                            Label { width: parent.width; text: modelData.detail; role: "small"; color: Theme.textDim; wrapMode: Text.WordWrap; elide: Text.ElideNone }
                        }
                    }
                }
                Label {
                    visible: side.modelData.says.length === 0
                    width: parent.width
                    text: side.modelData.id === People.myId && People.life.tell === true ? qsTr("Nothing of yours has been sent yet. Your own profile asks you first who may see it.")
                        : side.modelData.id === People.myId ? qsTr("Your statistics are hidden from friends, or there is not enough played yet.")
                                                            : qsTr("They hide their statistics, or have not played enough yet.")
                    color: Theme.textDim
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }
        }
    }

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Stop comparing")
            onClicked: {
                People.compare(sheet.page.personId, sheet.them, false)
                sheet.close()
            }
        },
        Button {
            text: qsTr("Close")
            onClicked: sheet.close()
        }
    ]
}

import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// What stands behind your hours, for you alone: how long your hands were on the game, where each hour comes from, and
// the few things Portal would rather ask than guess. A part with nothing to say is not there.
Column {
    id: sources

    property var life: ({})            // People.life
    property color tone: Theme.accent

    readonly property real measured: (life.on || 0) + (life.off || 0)
    readonly property var doubts: life.doubts || []
    readonly property var folder: life.folder || ({})
    readonly property var rows: [
        { icon: "clock", seconds: life.dated || 0, label: qsTr("Timed by Portal"), says: qsTr("Every session since Portal started recording them.") },
        { icon: "archive", seconds: life.undated || 0, label: qsTr("Older play time"), says: qsTr("From your instances' play time counters. They have no dates, so they aren't part of any year. A copied instance counts once.") },
        { icon: "globe", seconds: life.worlds || 0, label: qsTr("From imported worlds"), says: qsTr("Some worlds already had play time when they were added to Portal. Each world counts only once.") }
    ].filter(r => r.seconds >= 3600)
    property bool open: false

    spacing: 0
    visible: (life.total || 0) >= 3600 || doubts.length > 0 || (life.perhaps || 0) > 0 || (life.unnamed || 0) >= 3600 || folder.there === true

    // ---- Hands on, hands off

    Column {
        visible: sources.measured >= 3600
        width: parent.width
        spacing: 8
        bottomPadding: 22

        Accessible.role: Accessible.StaticText
        Accessible.name: hands.text + ". " + away.text

        Item {
            width: parent.width
            height: 20

            Label {
                id: hands
                text: qsTr("Active %1").arg(PeopleWords.hoursLong(sources.life.on || 0))
                role: "strong"
                tabular: true
            }
            Label {
                id: away
                anchors.right: parent.right
                text: qsTr("Away %1").arg(PeopleWords.hoursLong(sources.life.off || 0))
                color: Theme.textMuted
                tabular: true
            }
        }
        Row {
            width: parent.width
            height: 6
            spacing: 2

            Rectangle {
                width: Math.round((parent.width - 2) * (sources.life.on || 0) / Math.max(1, sources.measured))
                height: 6
                radius: 3
                color: sources.tone
            }
            Rectangle {
                width: Math.max(0, parent.width - 2 - Math.round((parent.width - 2) * (sources.life.on || 0) / Math.max(1, sources.measured)))
                height: 6
                radius: 3
                color: Theme.mix(sources.tone, Theme.window, Theme.dark ? 0.7 : 0.62)
            }
        }
        Label {
            width: Math.min(parent.width, 640)
            text: qsTr("Away starts five minutes after your last input, or when another window is in front. If Portal can't read your controller, long stretches without input count as neither. All of it counts as play time, and other players can't see this.")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
    }

    // ---- What Portal asks

    component Question: Item {
        id: question
        property string title
        property string detail
        property string yes
        property string name
        signal agreed()

        width: parent ? parent.width : 0
        height: Math.max(52, said.implicitHeight + 20)

        Rectangle {
            anchors.fill: parent
            anchors.bottomMargin: 6
            radius: Theme.radius
            color: Theme.surface
        }
        Column {
            id: said
            x: 14
            y: 7
            width: parent.width - x - agree.width - 28
            spacing: 2

            Label {
                width: parent.width
                text: question.title
                role: "strong"
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Label {
                width: parent.width
                text: question.detail
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.2
            }
        }
        Button {
            id: agree
            objectName: question.name
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: -3
            size: "sm"
            text: question.yes
            Accessible.description: question.title
            onClicked: question.agreed()
        }
    }

    Question {
        visible: (sources.life.unnamed || 0) >= 3600
        name: "lifeClaim"
        title: qsTr("Are %1 of older play time yours?").arg(PeopleWords.hoursLong(sources.life.unnamed || 0))
        detail: qsTr("More than one person has played on this PC, and there's no record of who played these hours. They aren't counted until one of you claims them.")
        yes: qsTr("They are mine")
        onAgreed: People.claimHours()
    }
    Repeater {
        model: sources.doubts.slice(0, 5)

        Question {
            required property var modelData
            required property int index
            name: "lifeDoubt-" + index
            title: modelData.of ? qsTr("%1 looks like a copy of %2").arg(modelData.name).arg(modelData.of) : qsTr("%1 already had play time when it was added").arg(modelData.name)
            detail: modelData.of ? qsTr("Its %1 are not counted, so that none count twice.").arg(PeopleWords.hoursLong(modelData.seconds))
                                 : qsTr("Its file does not say who played those %1, so they are not counted.").arg(PeopleWords.hoursLong(modelData.seconds))
            yes: modelData.of ? qsTr("Count them too") : qsTr("They are mine")
            onAgreed: People.countToo(modelData.instance)
        }
    }
    Question {
        visible: (sources.life.perhaps || 0) > 0
        name: "lifePerhaps"
        title: qsTr("Did you play %1 of your worlds somewhere else?").arg(PeopleWords.hoursLong(sources.life.perhaps || 0))
        detail: qsTr("Some worlds were played for longer than the instances they are in now. Those hours may already be counted with another instance, so they are left out for now.")
        yes: qsTr("Count them too")
        onAgreed: People.countPerhaps()
    }
    Question {
        visible: sources.folder.there === true && sources.folder.on !== true
        name: "lifeFolder"
        title: qsTr("Played in Minecraft's own launcher too?")
        detail: qsTr("Portal can read how long each world there was played. It only reads, and the worlds stay where they are.")
        yes: qsTr("Count those worlds")
        onAgreed: People.readOwnFolder(true)
    }

    // ---- Where each hour comes from

    Button {
        id: opener
        objectName: "lifeSources"
        visible: sources.rows.length > 0
        x: -10
        variant: "ghost"
        size: "sm"
        iconName: sources.open ? "chevron-up" : "chevron-down"
        text: qsTr("Where these hours come from")
        Accessible.checkable: true
        Accessible.checked: sources.open
        onClicked: sources.open = !sources.open
    }
    Column {
        visible: sources.open
        width: parent.width
        topPadding: 10
        spacing: 14

        Repeater {
            model: sources.rows

            Item {
                id: source
                required property var modelData
                width: parent.width
                height: sourceWords.implicitHeight

                Accessible.role: Accessible.StaticText
                Accessible.name: modelData.label + ", " + PeopleWords.hoursLong(modelData.seconds) + ". " + modelData.says

                Icon {
                    y: 2
                    name: source.modelData.icon
                    size: 16
                    color: Theme.textMuted
                }
                Column {
                    id: sourceWords
                    x: 28
                    width: Math.min(parent.width - x - 110, 560)
                    spacing: 2

                    Label { text: source.modelData.label; role: "strong"; width: parent.width }
                    Label {
                        width: parent.width
                        text: source.modelData.says
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.2
                    }
                }
                Label {
                    anchors.right: parent.right
                    text: PeopleWords.hoursLong(source.modelData.seconds)
                    role: "strong"
                    tabular: true
                }
            }
        }
        Label {
            visible: (sources.life.pcs || 0) > 1
            width: parent.width
            text: qsTr("Combined from %1 PCs.").arg(sources.life.pcs)
            role: "small"
            color: Theme.textMuted
        }
        Button {
            visible: sources.folder.on === true
            objectName: "lifeFolderOff"
            x: -10
            variant: "ghost"
            size: "sm"
            text: qsTr("Stop reading Minecraft's own folder")
            onClicked: People.readOwnFolder(false)
        }
    }
}

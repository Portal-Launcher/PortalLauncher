import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format

// Finds any Minecraft player by name and opens their profile, whether they use Portal or not. Mojang is asked once, when
// Enter or the button is pressed; whom this PC knows already is offered as the name is typed. People.findPlayer() opens it; People.lookUp(name) from elsewhere opens it only when the
// name leads nowhere, to say so.
Dialog {
    id: find
    objectName: "findPlayer"

    readonly property var looking: People.looking
    readonly property string typed: field.text.trim()
    readonly property bool odd: typed.length > 0 && !/^[A-Za-z0-9_]{1,16}$/.test(typed)
    readonly property string problem: {
        if (odd)
            return typed.length > 16 ? qsTr("Minecraft names are 16 characters or shorter.") : qsTr("Minecraft names only use letters, numbers and _.")
        if (!looking.name || looking.name.toLowerCase() !== typed.toLowerCase())
            return ""
        switch (looking.state) {
        case "nobody": return qsTr("Minecraft has no player called \"%1\". They may have changed their name.").arg(typed)
        case "limited": return qsTr("Mojang is turning away questions for a moment. Try again in a minute.")
        case "offline": return qsTr("Mojang could not be reached. Try again in a moment.")
        }
        return ""
    }

    function ask() {
        if (typed.length > 0 && !odd)
            People.lookUp(typed)
    }
    // Opened with a name that was looked for somewhere else.
    function start(name) {
        field.text = name
        open()
    }

    width: Math.min(460, roomWide - 48)
    // Its upper edge stays where it is when it has something to say.
    y: Math.round(roomHigh * 0.3)
    title: qsTr("Find a player")
    subtitle: qsTr("By their Minecraft name, whether they use Portal or not.")

    onOpened: {
        field.forceActiveFocus()
        field.selectAll()
    }
    onClosed: People.stopLooking()

    // Friends first, then those met in a game or followed. With nothing typed, whom they played with last.
    readonly property var near: {
        if (!opened || odd || People.revision < 0)
            return []
        const want = typed.toLowerCase()
        const plain = id => String(id).replace(/-/g, "")
        const friends = Friends.source !== "portal" ? [] : Friends.all.filter(f => want.length > 0 && ((f.nick || "") + " " + f.name).toLowerCase().includes(want))
            .map(f => ({ id: plain(f.userId), name: f.name, line: f.nick && f.nick !== f.name ? qsTr("%1, your friend").arg(f.nick) : qsTr("Your friend") }))
        const others = People.known(typed, 12).filter(p => !friends.some(f => f.id === p.id) && !Friends.hidesPlayer(p.id.replace(/^(.{8})(.{4})(.{4})(.{4})(.{12})$/, "$1-$2-$3-$4-$5")))
            .map(p => ({ id: p.id, name: p.name, line: p.was.length > 0 ? qsTr("Was called %1, played with you %2").arg(p.was).arg(Format.agoInside(p.met)) : p.follows ? qsTr("You follow them") : qsTr("Played with you %1").arg(Format.agoInside(p.met)) }))
        return friends.concat(others).slice(0, 6)
    }

    Connections {
        target: People
        // Found: their profile is what comes next.
        function onOpenRequested() { find.close() }
    }

    Column {
        width: parent.width
        spacing: 10

        Row {
            width: parent.width
            spacing: 8

            TextField {
                id: field
                objectName: "findPlayerName"
                width: parent.width - go.width - 8
                iconName: "user-round"
                placeholderText: qsTr("Minecraft name")
                maximumLength: 40
                invalid: find.problem.length > 0
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                onAccepted: find.ask()
            }
            Button {
                id: go
                objectName: "findPlayerGo"
                variant: "primary"
                text: qsTr("Find")
                busy: find.looking.state === "asking"
                enabled: find.typed.length > 0 && !find.odd
                onClicked: find.ask()
            }
        }
        Label {
            visible: text.length > 0
            width: parent.width
            text: find.problem
            color: Theme.danger
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        Column {
            visible: find.near.length > 0
            width: parent.width
            spacing: 2

            Label {
                width: parent.width
                text: find.typed.length > 0 ? qsTr("You know") : qsTr("Played with lately")
                role: "small"
                color: Theme.textMuted
                bottomPadding: 4
            }
            Repeater {
                model: find.near

                T.AbstractButton {
                    id: one
                    required property var modelData
                    objectName: "findPlayerKnown"
                    width: parent.width
                    height: 46
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.name + ", " + modelData.line
                    Keys.onReturnPressed: click()
                    Keys.onEnterPressed: click()
                    onClicked: People.open(modelData.id, modelData.name)

                    background: Rectangle {
                        radius: Theme.radius
                        color: one.down ? Theme.pressed : one.hovered ? Theme.hover : "transparent"
                        FocusRing { visible: one.visualFocus; ringRadius: parent.radius }
                    }
                    contentItem: Item {
                        PersonFace {
                            id: head
                            x: 8
                            anchors.verticalCenter: parent.verticalCenter
                            size: 30
                            uuid: one.modelData.id
                            name: one.modelData.name
                        }
                        Column {
                            x: 50
                            width: parent.width - x - 8
                            anchors.verticalCenter: parent.verticalCenter
                            Label { width: parent.width; text: one.modelData.name; role: "strong" }
                            Label { width: parent.width; text: one.modelData.line; role: "small"; color: Theme.textMuted }
                        }
                    }
                }
            }
        }
    }
}

import QtQuick
import Portal
import Portal.Backend

// Finds any Minecraft player by name and opens their profile, whether they use Portal or not. Mojang is asked once, when
// Enter or the button is pressed. People.findPlayer() opens it; People.lookUp(name) from elsewhere opens it only when the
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
    }
}

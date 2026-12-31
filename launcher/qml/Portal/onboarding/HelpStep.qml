import QtQuick
import Portal
import Portal.Backend

// On unless somebody takes the tick away (the owner's choice, December 25, 2026). The words say what is sent before
// anything is: the answer is kept when this step is left, whichever way (keep(), which SetupFlow.leave calls too).
// A no given before stays a no. What the person plays is not part of it: that is "Keep my play statistics" in Settings.
SetupStep {
    id: step

    title: qsTr("Help make Portal better")
    lead: qsTr("When a game crashes or runs badly, this helps find out why and fix it for everyone.")
    bodyNatural: column.height

    readonly property bool waits: !Together.online && Together.state !== "connecting"

    // A no from before, or from an account that answers while this is up, takes the tick away. Nothing here ever sets it:
    // bound to the answer, the tick came back by itself whenever Together changed, over the no of whoever took it away.
    readonly property bool saidNo: Together.helpAnswer === "no"
    onSaidNoChanged: if (saidNo) agree.checked = false
    Component.onCompleted: if (saidNo) agree.checked = false

    // Called by the flow once the step is on screen. It is built ahead of that, and a question nobody
    // has seen yet still has the note in the window to ask it.
    function arrived() {
        Together.helpTold() // not asked a second time by the note
    }

    // The words were read here, so the note in the window does not come as well.
    function keep() {
        const on = agree.checked // read before anything is told: what changes in Together must have no say in it
        Together.helpTold()
        if (Together.helpAnswer !== (on ? "yes" : "no"))
            Together.answerHelp(on, on) // the words below name the hardware
    }

    function primary() {
        keep()
        host.next()
    }

    Column {
        id: column
        width: Math.min(parent.width, 660)
        spacing: step.compact ? 14 : 22

        // Above the list, so that nobody goes on without seeing that it is on: in a small window the list scrolls.
        CheckBox {
            id: agree
            objectName: "setupHelp"
            width: Math.min(implicitWidth, parent.width)
            checked: true
            text: qsTr("Help make Portal better")
            // A no is kept the moment it is given, so closing the window here does not lose it. The yes waits for keep().
            onToggled: if (!checked) step.keep()
        }

        // What they get for it, where the tick is. True only for people who help (InstanceItem, "Packs of this size").
        Label {
            width: parent.width
            text: qsTr("Once enough people help, Portal also shows you how fast your packs start compared with PCs like yours.")
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }

        // That it is kept with their account stands with the tick: the list below may go on past the edge of the window.
        // Who can see it is on the page the button opens, in Settings and on the privacy page (the owner's choice).
        Label {
            width: parent.width
            text: qsTr("Never your files, logs, chat or what you search for. It is saved with your Portal account, and you can change your mind any time in Settings.")
                + (step.waits ? " " + qsTr("Portal is not connected to an account now, so your answer is kept on this PC until it is.") : "")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }

        Button {
            objectName: "setupHelpMore"
            size: "sm"
            text: qsTr("See exactly what is sent")
            trailingIconName: "external-link"
            onClicked: App.openExternal("https://portallauncher.com/help/what-is-sent")
        }

        Panel {
            width: parent.width
            height: kinds.height + 24

            Column {
                id: kinds
                y: 12
                width: parent.width

                Repeater {
                    model: [
                        { icon: "triangle-alert", name: qsTr("What goes wrong"), text: qsTr("For a crash, when it happened, what kind it was, the exit code, the mod that likely caused it and whether Fix it worked. Installs, updates, imports, sign-ins and joining friends that failed, and why.") },
                        { icon: "gauge", name: qsTr("How your games run"), text: qsTr("How long each start took, the frame rate, the Minecraft version and loader, how many mods, what stopped it, and whether the PC or Portal shut down while you played. When you first had an instance, pressed Play and got into a game. On a server, whether its numbers were counted. While you keep play statistics, also which pack it was.") },
                        { icon: "cpu", name: qsTr("What kind of PC you have"), text: qsTr("The names of your processor and graphics cards, such as AMD Ryzen 7 5800X, and which card the game ran on. Also the processor's cores, memory and how much the game gets, screens, system, Java, Portal's version and your country.") },
                        { icon: "layout-grid", name: qsTr("Which features you use"), text: qsTr("How many times a day, such as opening Discover or updating a pack. Where in Discover you installed something, and how often a search found nothing. Never what you searched for.") }
                    ]

                    Item {
                        id: kind
                        required property var modelData
                        width: parent.width
                        height: words.height + (step.compact ? 14 : 20)

                        Icon {
                            x: 18
                            y: words.y + 2
                            name: kind.modelData.icon
                            size: 18
                            color: Theme.textMuted
                        }
                        Column {
                            id: words
                            x: 52
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 18
                            spacing: 2

                            Label {
                                width: parent.width
                                text: kind.modelData.name
                                role: "strong"
                            }
                            Label {
                                width: parent.width
                                text: kind.modelData.text
                                role: "small"
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                lineHeight: 1.25
                            }
                        }
                    }
                }
            }
        }
    }
}

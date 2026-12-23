import QtQuick
import Portal
import Portal.Backend

// One question, answered with a plain yes or no. Neither button is chosen
// beforehand or stands out, Enter picks neither, and until somebody answers
// nothing of the kind is sent. What the person plays is not part of it: that is
// "Keep my play statistics" in Settings.
SetupStep {
    id: step

    title: qsTr("Help make Portal better?")
    lead: qsTr("Portal can send a little about how it runs for you, so what breaks or goes unused can be found and fixed.")
    footer: false
    question: true
    bodyNatural: column.height

    readonly property bool waits: !Together.online && Together.state !== "connecting"

    // Called by the flow once the step is on screen. It is built ahead of that, and a question nobody
    // has seen yet still has the note in the window to ask it.
    function arrived() {
        Together.helpTold() // not asked a second time by the note
    }

    function primary() {
        if (Together.helpAnswer.length > 0)
            host.next()
    }

    function answer(yes) {
        Together.answerHelp(yes, yes) // the words below name the hardware
        host.next()
    }

    Column {
        id: column
        width: Math.min(parent.width, 660)
        spacing: step.compact ? 14 : 22

        Panel {
            width: parent.width
            height: kinds.height + 24

            Column {
                id: kinds
                y: 12
                width: parent.width

                Repeater {
                    model: [
                        { icon: "layout-grid", name: qsTr("Which features you use"), text: qsTr("How many times a day, such as opening Discover or updating a pack.") },
                        { icon: "cpu", name: qsTr("What kind of PC you have"), text: qsTr("The names of your processor and graphics cards, such as AMD Ryzen 7 5800X, and which card the game ran on. Also the processor's cores, memory and how much the game gets, screens, system, Java, Portal's version and your country.") },
                        { icon: "triangle-alert", name: qsTr("How your games start and end"), text: qsTr("How long a start took, on which version and loader, what stopped it, and whether the PC or Portal went off while you played. When you first had an instance, pressed Play and got into a game. On a server, whether its numbers were counted. For a crash also when it was, the exit code, the mod it came down to and whether Fix it worked.") }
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

        Label {
            width: parent.width
            text: qsTr("Portal's admin can see it with your account. Never your files, logs or chat. Change your answer any time in Settings.")
                + (step.waits ? " " + qsTr("Portal is not connected to an account now, so your answer is kept on this PC until it is.") : "")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }

        Row {
            spacing: 12

            Repeater {
                model: [{ answer: "yes", text: qsTr("Yes, help") }, { answer: "no", text: qsTr("No, thanks") }]

                Button {
                    required property var modelData
                    readonly property bool chosen: Together.helpAnswer === modelData.answer

                    objectName: "setupHelp-" + modelData.answer
                    width: 180
                    size: "lg"
                    // Only when they come back to it: their own answer.
                    iconName: chosen ? "check" : ""
                    text: modelData.text
                    Accessible.name: chosen ? qsTr("%1, chosen").arg(modelData.text) : modelData.text
                    onClicked: step.answer(modelData.answer === "yes")
                }
            }
        }
    }
}

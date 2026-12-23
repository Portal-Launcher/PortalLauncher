import QtQuick
import Portal
import Portal.Backend

// The first question of editing: who sees your profile. One answer for everything, and the parts keep their own choice
// beside them for whoever wants to say more.
Item {
    id: lead

    property var page: null

    readonly property var parts: ["words", "hours", "stats", "packs", "capes", "names", "friends", "badges", "joined"]
    readonly property var choices: parts.map(part => page.who[part] || "friends")
    readonly property string value: choices.every(c => c === choices[0]) ? choices[0] : ""
    readonly property int open_: choices.filter(c => c === "everyone").length

    function all(audience) {
        const who = {}
        for (const part of parts)
            who[part] = audience
        People.change({ who: who })
    }

    implicitHeight: box.height + 28

    Rectangle {
        id: box
        width: parent.width
        height: words.height + 28
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: Theme.line

        Column {
            id: words
            x: 16
            y: 14
            width: parent.width - 32
            spacing: 10

            Item {
                width: parent.width
                height: Math.max(who.height, texts.height)

                Column {
                    id: texts
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - who.width - 16
                    spacing: 2
                    Label { text: qsTr("Who sees your profile"); role: "strong"; width: parent.width }
                    Label {
                        width: parent.width
                        text: lead.value === "friends" ? qsTr("Your friends on Portal, and nobody else.")
                            : lead.value === "nobody" ? qsTr("Only you.")
                            : lead.value === "everyone" ? qsTr("Every player with a Portal account.")
                            : lead.open_ > 0 ? qsTr("You chose for each part. %1 of %2 are open to everyone.").arg(lead.open_).arg(lead.parts.length) : qsTr("You chose for each part.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    // Said where it is chosen, for as long as nobody has seen the page.
                    Label {
                        objectName: "personDoneShows"
                        visible: People.life.tell === true && lead.value !== "nobody"
                        width: parent.width
                        text: qsTr("Nobody has seen it yet. That starts when you press Done.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
                Segmented {
                    id: who
                    objectName: "personWho"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    value: lead.value
                    options: [
                        { value: "nobody", label: qsTr("Only you") },
                        { value: "friends", label: qsTr("Friends") },
                        { value: "everyone", label: qsTr("Everyone") }
                    ].concat(lead.value.length === 0 ? [{ value: "", label: qsTr("Mixed") }] : [])
                    onPicked: v => {
                        if (v === "everyone")
                            lead.page.askEveryone(lead.parts, qsTr("your whole profile"))
                        else if (v.length > 0)
                            lead.all(v)
                    }
                }
            }
            Item {
                visible: lead.page !== null && lead.page.badges.length > 0
                width: parent.width
                height: 32
                Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Badges"); role: "strong" }
                AudienceChip {
                    objectName: "audience-badges"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    usual: lead.page ? lead.page.usual : ""
                    about: qsTr("your badges")
                    audience: lead.page.who.badges || "friends"
                    onPicked: audience => lead.page.choose("badges", audience)
                    onAskEveryone: lead.page.askEveryone(["badges"], about)
                }
            }
            Item {
                width: parent.width
                height: 32
                Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("When you joined Minecraft and Portal"); role: "strong" }
                AudienceChip {
                    objectName: "audience-joined"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    usual: lead.page ? lead.page.usual : ""
                    about: qsTr("when you joined")
                    audience: lead.page.who.joined || "friends"
                    onPicked: audience => lead.page.choose("joined", audience)
                    onAskEveryone: lead.page.askEveryone(["joined"], about)
                }
            }
        }
    }
}

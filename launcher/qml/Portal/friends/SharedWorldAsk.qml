import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "Social.js" as Social
import "WorldWords.js" as Words

// One question about a world friends keep going together, before something happens that the others notice as well:
// what it means for them is said here, not after.
Dialog {
    id: dialog

    // "without", "alone", "question", "back", "end", "leave", "over", "scripts", "undo"
    property string kind: ""
    property string worldId: ""
    // The evening to go back to.
    property var extra: null
    // Kept while the window fades out, when the world may be gone already.
    property var world: ({})

    function ask(id, kind, extra) {
        const now = SharedWorlds.world(id)
        if (now.id === undefined)
            return
        dialog.worldId = id
        dialog.kind = kind
        dialog.extra = extra || null
        dialog.world = now
        open()
    }

    // Answered somewhere else, or over by itself.
    Connections {
        target: SharedWorlds
        enabled: dialog.opened
        function onChanged() {
            const now = SharedWorlds.world(dialog.worldId)
            const still = { without: ["missing", "left", "played"], alone: ["offline"], question: ["question"], over: ["over"] }[dialog.kind]
            if (now.id === undefined || (still && still.indexOf(now.state) < 0))
                dialog.close()
        }
    }

    readonly property string name: world.name || ""
    readonly property string who: world.who || ""
    // Also when Portal can't see it right now: only what is surely nothing goes without a question.
    readonly property bool hasCopy: (world.here || 0) > 0 || world.unsure === true
    readonly property int behind: Math.max(0, (world.number || 0) - (world.here || 0))

    readonly property var words: {
        switch (kind) {
        case "without":
            return {
                title: who ? qsTr("Go on without %1's evening?").arg(who) : qsTr("Go on without this evening?"),
                text: (!who ? qsTr("Somebody has %1 open, or their PC went away in the middle.").arg(name) : world.state === "left" ? qsTr("%1's PC went away while they had %2 open. What was built since is only there.").arg(who).arg(name)
                                              : qsTr("The newest evening in %1 is only on %2's PC. What is here is %3 older.").arg(name).arg(who).arg(Words.evenings(Math.max(1, behind))))
                      + " " + qsTr("If you go on now, everybody goes on from what you have here. Theirs isn't lost: it becomes a world of their own.") + (world.mine ? " " + qsTr("For 30 days you can also put it back.") : ""),
                stay: qsTr("Wait for it"), go: qsTr("Go on without it"), look: "primary"
            }
        case "alone":
            return {
                title: qsTr("Play %1 without Portal?").arg(name),
                text: qsTr("Portal can't see whether somebody else is playing it. If nobody is, your evening counts like any other as soon as Portal is back. If somebody is, yours becomes a world of its own."),
                stay: qsTr("Not now"), go: qsTr("Play anyway"), look: "primary"
            }
        case "question":
            return {
                title: qsTr("Minecraft stopped in the middle of %1").arg(name),
                text: qsTr("Use this evening, or go back to before it? If you use it, everybody goes on from it. If you go back, it stays here as a world of your own."),
                stay: qsTr("Go back to before it"), go: qsTr("Use this evening"), look: damage.length > 0 ? "secondary" : "primary"
            }
        case "back":
            return {
                title: qsTr("Go back to an earlier evening?"),
                text: qsTr("%1 goes back to how it was %2, for everybody. The evenings after it stay on this PC for now, so you can change your mind.").arg(name).arg(extra ? Format.agoInside(extra.at) : ""),
                stay: qsTr("Cancel"), go: qsTr("Go back to it"), look: "danger"
            }
        case "undo":
            return {
                title: !extra || extra.saves === 1 ? qsTr("Put that evening back?") : qsTr("Put %Ln evenings back?", "", extra.saves),
                text: qsTr("%1 goes on from where it was before somebody went on without it, for everybody. What was played since is kept beside it in the same way, so you can change your mind.").arg(name),
                stay: qsTr("Cancel"), go: qsTr("Put back"), look: "primary"
            }
        case "end":
            return {
                title: qsTr("Stop sharing %1?").arg(name),
                text: qsTr("It stays with you as a world of your own. Friends who may carry it on keep the copy they have, and Portal can't take that back from their PCs."),
                stay: qsTr("Cancel"), go: qsTr("Stop sharing"), look: "danger"
            }
        case "leave":
            return {
                title: qsTr("Leave %1?").arg(name),
                text: world.carries ? qsTr("The others go on without you. You choose whether your copy becomes a world of your own or goes.") : qsTr("The others go on without you. %1 can let you in again.").arg(world.ownerName),
                stay: qsTr("Cancel"), go: qsTr("Leave"), look: "danger"
            }
        case "over":
            return {
                title: qsTr("%1 is no longer shared with you").arg(name),
                text: hasCopy ? qsTr("What is on this PC is yours to keep. As a world of your own it goes to Singleplayer, and nobody else sees it. Deleting it can't be undone.")
                              : qsTr("There is no copy of it on this PC."),
                stay: hasCopy ? qsTr("Delete it") : "", go: hasCopy ? qsTr("Keep it as my own") : qsTr("OK"), look: "primary"
            }
        case "scripts":
            return {
                title: qsTr("%1 needs the same pack").arg(name),
                text: qsTr("Your mods are the same, but the pack's own scripts and default settings are not, and they change the rules of the world. Portal doesn't take those from somebody's PC. Get the same version of the pack as the others.")
                      + (world.mine ? " " + qsTr("If you changed them on purpose, play it, and the others need the same to open it.") : ""),
                stay: world.mine ? qsTr("Not now") : "", go: world.mine ? qsTr("I changed them, play") : qsTr("OK"), look: world.mine ? "secondary" : "primary"
            }
        }
        return { title: "", text: "", stay: "", go: "", look: "primary" }
    }
    readonly property var damage: kind === "question" ? (world.damage || []) : []

    function answer(yes) {
        const id = worldId
        close()
        switch (kind) {
        case "without": if (yes) SharedWorlds.goOnWithout(id); break
        case "alone": if (yes) SharedWorlds.playUnseen(id); break
        case "question": if (yes) SharedWorlds.useEvening(id); else SharedWorlds.leaveEvening(id); break
        case "back": if (yes) SharedWorlds.goBack(id, extra.mark); break
        case "undo": if (yes && extra) SharedWorlds.bringBack(id, extra.batch); break
        case "end": if (yes) SharedWorlds.end(id); break
        case "leave": if (yes) SharedWorlds.agree(id, false, false); break
        case "over":
            if (yes && hasCopy)
                SharedWorlds.keepAsOwn(id)
            else
                SharedWorlds.forget(id)
            break
        case "scripts": if (yes && world.mine) SharedWorlds.playAsIs(id); break
        }
    }

    objectName: "sharedWorldAsk"
    title: words.title
    subtitle: words.text
    onOpened: (words.stay.length > 0 && words.look !== "primary" ? stayButton : goButton).forceActiveFocus()

    Column {
        visible: dialog.damage.length > 0
        width: parent ? parent.width : 0
        spacing: 6

        Label {
            text: qsTr("Portal looked through this evening and found:")
            role: "small"
            color: Theme.textMuted
        }
        Repeater {
            model: dialog.damage.slice(0, 4)

            Label {
                required property string modelData
                width: parent.width
                text: modelData
                role: "small"
                color: Theme.warning
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
        Label {
            visible: dialog.damage.length > 4
            text: qsTr("and %Ln more", "", dialog.damage.length - 4)
            role: "small"
            color: Theme.textMuted
        }
    }

    actions: [
        Button {
            id: stayButton
            objectName: "sharedWorldStay"
            visible: text.length > 0
            variant: dialog.kind === "over" ? "dangerQuiet" : "secondary"
            text: dialog.words.stay
            onClicked: dialog.answer(false)
        },
        Button {
            id: goButton
            objectName: "sharedWorldYes"
            variant: dialog.words.look
            text: dialog.words.go
            onClicked: dialog.answer(true)
        }
    ]
}

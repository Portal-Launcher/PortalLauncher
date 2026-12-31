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
                title: who ? qsTr("Continue without %1's latest save?").arg(who) : qsTr("Continue without the latest save?"),
                text: (!who ? qsTr("Someone has %1 open, or their PC disconnected while they were playing.").arg(name) : world.state === "left" ? qsTr("%1's PC disconnected while they had %2 open. Anything built since then is only on their PC.").arg(who).arg(name)
                                              : qsTr("The latest save of %1 is only on %2's PC. The one on this PC is %3 older.").arg(name).arg(who).arg(Words.evenings(Math.max(1, behind))))
                      + " " + qsTr("If you continue now, everyone continues from the save on this PC. Theirs isn't lost. It becomes a separate world.") + (world.mine ? " " + qsTr("You can undo this for 30 days.") : ""),
                stay: qsTr("Wait"), go: qsTr("Continue without it"), look: "primary"
            }
        case "alone":
            return {
                title: qsTr("Play %1 without Portal?").arg(name),
                text: qsTr("Portal can't check if someone else is playing it. If no one is, your progress syncs when Portal is back online. If someone is, yours becomes a separate world."),
                stay: qsTr("Not now"), go: qsTr("Play anyway"), look: "primary"
            }
        case "question":
            return {
                title: qsTr("Minecraft closed unexpectedly in %1").arg(name),
                text: qsTr("Use this save, or go back to the one before it? If you use it, everyone continues from it. If you go back, it stays on this PC as a separate world."),
                stay: qsTr("Go back"), go: qsTr("Use this save"), look: damage.length > 0 ? "secondary" : "primary"
            }
        case "back":
            return {
                title: qsTr("Restore an earlier save?"),
                text: qsTr("%1 goes back to how it was %2, for everyone. The newer saves stay on this PC for now, so you can undo this.").arg(name).arg(extra ? Format.agoInside(extra.at) : ""),
                stay: qsTr("Cancel"), go: qsTr("Restore"), look: "danger"
            }
        case "undo":
            return {
                title: !extra || extra.saves === 1 ? qsTr("Restore that save?") : qsTr("Restore %Ln saves?", "", extra.saves),
                text: qsTr("%1 goes back to where it was before someone continued without it, for everyone. What was played since is kept too, so you can undo this.").arg(name),
                stay: qsTr("Cancel"), go: qsTr("Restore"), look: "primary"
            }
        case "end":
            return {
                title: qsTr("Stop sharing %1?").arg(name),
                text: world.here > 0 ? qsTr("It stays on your PC as your own world. Friends who can host keep their copy, and Portal can't delete it from their PCs.")
                                       + (world.inMyDrive && SharedWorlds.drive.state === "connected" ? " " + qsTr("Your copy in Google Drive stays for 30 days.") : "")
                                     : qsTr("There is no copy of it on this PC."),
                stay: qsTr("Cancel"), go: qsTr("Stop sharing"), look: "danger"
            }
        case "leave":
            return {
                title: qsTr("Leave %1?").arg(name),
                text: world.carries ? qsTr("The others keep playing without you. You can keep your copy as your own world or delete it.") : qsTr("The others keep playing without you. %1 can add you again.").arg(world.ownerName),
                stay: qsTr("Cancel"), go: qsTr("Leave"), look: "danger"
            }
        case "over":
            return {
                title: qsTr("%1 is no longer shared with you").arg(name),
                text: hasCopy ? qsTr("You can keep the copy on this PC as your own world in Singleplayer, or delete it. Deleting it can't be undone.")
                              : qsTr("There is no copy of it on this PC."),
                stay: hasCopy ? qsTr("Delete it") : "", go: hasCopy ? qsTr("Keep as my own world") : qsTr("OK"), look: "primary"
            }
        case "scripts":
            return {
                title: qsTr("%1 needs the same pack").arg(name),
                text: qsTr("You have the same mods, but different pack scripts and default settings, and those change the rules of the world. Portal can't copy them from another PC, so get the same version of the pack as the others.")
                      + (world.mine ? " " + qsTr("If you changed them on purpose, you can still play, but the others need the same changes to open it.") : ""),
                stay: world.mine ? qsTr("Not now") : "", go: world.mine ? qsTr("Play anyway") : qsTr("OK"), look: world.mine ? "secondary" : "primary"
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
            text: qsTr("Portal checked this save and found:")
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

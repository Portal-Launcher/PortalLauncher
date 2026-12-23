import QtQuick
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords

// Finds the mod that breaks the game by switching some off: each test halves the mods it could be,
// a mod is never off without the mods that need it, and everything is put back when it ends.
Dialog {
    id: dialog

    property var health: null
    property var content: null
    property var instance: null

    // { title, detail, undo } once the player has decided, for the page's message with Undo.
    signal finished(var said)
    signal updateRequested(var mod)
    signal reviewRequested(var mod)

    readonly property var hunt: health ? health.hunt : null
    readonly property string state: hunt === null || hunt.state === "paused" ? "intro" : hunt.state
    readonly property bool over: state === "found" || state === "wentAway" || state === "mixed" || state === "changed"
    readonly property bool gameOpen: instance !== null && (instance.running || instance.launching)
    readonly property int modsOn: content ? content.enabledCount : 0
    readonly property var culprits: hunt && hunt.culprits ? hunt.culprits : []
    readonly property bool shared: instance !== null && (instance.shareRole === "member" || instance.shareRole === "owner")
    // The copy of the worlds that is made before the first test: "", "copying", "done", "failed" or "without".
    readonly property var copies: hunt && hunt.worlds ? hunt.worlds : null
    readonly property string copy: copies ? copies.state : ""

    function suspectsLeft() {
        return hunt ? InstanceWords.count(hunt.suspects) : ""
    }

    objectName: "huntDialog"
    width: Math.min(560, roomWide - 48)
    // A test in progress is not closed from here: the game has the files open.
    dismissable: !(state === "testing")
    title: {
        switch (state) {
        case "intro": return qsTr("Find the mod that breaks the game")
        case "found": return culprits.length > 1 ? qsTr("Found them") : qsTr("Found it")
        case "wentAway": return qsTr("It did not crash this time")
        case "mixed": return qsTr("The answers do not agree")
        case "changed": return qsTr("The mods changed during the search")
        case "ask": return qsTr("Did it get past where it crashed?")
        default: return qsTr("Test %1 of about %2").arg(hunt.round).arg(Math.max(hunt.round, hunt.rounds))
        }
    }
    subtitle: ""

    // Closing half way keeps the search to pick up later; closing at the end leaves everything as it was.
    onClosed: {
        if (!health || hunt === null || hunt.state === "paused")
            return
        if (over)
            health.stopHunt()
        else
            health.pauseHunt()
    }

    // ---- Before it starts -------------------------------------------------------

    Column {
        visible: dialog.state === "intro"
        width: parent.width
        spacing: 10

        Label {
            width: parent.width
            text: qsTr("Portal switches some of the %1 mods off, you start the game, and each test halves the mods it could be. About %2 tests, a few minutes each.")
                  .arg(InstanceWords.count(dialog.modsOn)).arg(Math.ceil(Math.log2(Math.max(2, dialog.modsOn))) + 1)
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Label {
            width: parent.width
            text: qsTr("A mod is never switched off without the mods that need it. When the search ends, every mod is back the way it is now, even if Portal is closed halfway, and only the change you choose is made.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Label {
            width: parent.width
            text: qsTr("Your worlds are copied before the first test, in case a crash damages one.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Label {
            visible: dialog.shared
            width: parent.width
            text: qsTr("Tests never get the owner's latest version or push anything to your friends.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
        }
    }

    // ---- A test -------------------------------------------------------------------

    Column {
        visible: dialog.state === "ready" || dialog.state === "testing" || dialog.state === "ask"
        width: parent.width
        spacing: 12

        ProgressBar {
            width: parent.width
            value: dialog.hunt && dialog.hunt.rounds > 0 ? (dialog.hunt.round - 1) / Math.max(dialog.hunt.round, dialog.hunt.rounds) : 0
        }

        // How the last test went, with the way to take the answer back.
        Row {
            visible: dialog.hunt !== null && String(dialog.hunt.last || "").length > 0 && dialog.state !== "ask"
            width: parent.width
            spacing: 8

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: dialog.hunt && dialog.hunt.last === "crashed" ? "circle-alert" : "check"
                size: 15
                color: dialog.hunt && dialog.hunt.last === "crashed" ? Theme.danger : Theme.positive
            }
            Label {
                id: lastLine
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width - 23 - (takeBack.visible ? takeBack.width + 8 : 0))
                text: !dialog.hunt ? "" : dialog.hunt.last === "crashed" ? qsTr("Test %1 crashed, so it is among the mods that were on.").arg(dialog.hunt.tests)
                                                                         : qsTr("Test %1 worked, so it is among the mods that were off.").arg(dialog.hunt.tests)
                role: "small"
                color: Theme.textMuted
            }
            Button {
                id: takeBack
                objectName: "huntTakeBack"
                visible: dialog.hunt !== null && dialog.hunt.canTakeBack === true
                anchors.verticalCenter: parent.verticalCenter
                variant: "ghost"
                size: "sm"
                text: qsTr("Take it back")
                onClicked: dialog.health.takeBackHunt()
            }
        }

        Label {
            width: parent.width
            text: {
                const h = dialog.hunt
                if (!h)
                    return ""
                if (h.phase === "confirm")
                    return h.tried.length > 0 ? qsTr("Only %1 is on for this test, with what it needs, to be sure").arg(h.tried.join(", "))
                                              : qsTr("One mod left: this test has only it on, with what it needs, to be sure")
                if (h.phase === "allOn")
                    return qsTr("Every test so far worked, so this one has every mod on")
                return qsTr("%1 of %2 mods on").arg(InstanceWords.count(h.on)).arg(InstanceWords.count(h.total))
            }
            role: "heading"
            tabular: true
            wrapMode: Text.WordWrap
        }
        Label {
            visible: dialog.hunt !== null && dialog.hunt.phase === "search"
            width: parent.width
            text: qsTr("It is one of %1 still in question.").arg(dialog.suspectsLeft())
            role: "small"
            color: Theme.textMuted
            tabular: true
        }
        Label {
            visible: dialog.hunt !== null && dialog.hunt.off > 0 && dialog.hunt.offNames !== undefined
            width: parent.width
            text: dialog.hunt && dialog.hunt.offNames ? (dialog.hunt.off > dialog.hunt.offNames.length
                                 ? qsTr("Off for this test: %1 and %2 more").arg(dialog.hunt.offNames.join(", ")).arg(InstanceWords.count(dialog.hunt.off - dialog.hunt.offNames.length))
                                 : qsTr("Off for this test: %1").arg(dialog.hunt.offNames.join(", "))) : ""
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }

        // The copy of the worlds, in one line; when it failed, the choice is in the buttons below.
        Label {
            objectName: "huntCopy"
            visible: text.length > 0 && dialog.state === "ready"
            width: parent.width
            text: {
                switch (dialog.copy) {
                case "copying":
                    return dialog.copies.of > 1 ? qsTr("Copying your worlds first, %1 of %2.").arg(dialog.copies.at).arg(dialog.copies.of) : qsTr("Copying your worlds first.")
                case "done": return qsTr("Your worlds are copied. The copies are with each world's backups.")
                case "failed": return qsTr("Your worlds could not be copied. %1").arg(dialog.copies.problem)
                case "without": return qsTr("There is no fresh copy of your worlds. Test in a new world if you can.")
                default: return ""
                }
            }
            role: "small"
            color: dialog.copy === "failed" || dialog.copy === "without" ? Theme.warning : Theme.textDim
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }

        // Something the last test taught: a mod that needs another, or a start that did not happen.
        Label {
            visible: text.length > 0
            width: parent.width
            text: dialog.hunt ? (dialog.hunt.note || "") : ""
            role: "small"
            color: Theme.warning
            wrapMode: Text.WordWrap
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }

        Label {
            width: parent.width
            text: {
                const h = dialog.hunt
                if (!h)
                    return ""
                if (dialog.state === "ask")
                    return qsTr("The game closed without crashing, but only you know whether it got as far as it did before.")
                if (h.reading)
                    return qsTr("Reading how it went.")
                if (dialog.state === "testing") {
                    if (!h.up)
                        return qsTr("The game is starting with this set.")
                    if (h.seenPast)
                        return qsTr("It got past where it crashed before. Close the game and the next test is set up.")
                    return qsTr("Play to where it crashed before, then close the game. If it crashes, Portal sees it.")
                }
                return h.detects ? qsTr("Press Play. If it crashes, or gets past where it crashed before, Portal sees it; close the game and the next test is set up.")
                                 : qsTr("Press Play and go to where it crashed before, then close the game and say how it went.")
            }
            color: dialog.state === "testing" && dialog.hunt && dialog.hunt.seenPast ? Theme.positive : Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }

        // Answers for a test the player ran and judged themselves.
        Row {
            visible: dialog.state === "ready" || dialog.state === "ask"
            spacing: 8

            Label {
                visible: dialog.state === "ready"
                anchors.verticalCenter: parent.verticalCenter
                rightPadding: 4
                text: qsTr("Tested it already?")
                role: "small"
                color: Theme.textDim
            }
            Button {
                objectName: "huntCrashes"
                size: dialog.state === "ask" ? "md" : "sm"
                variant: dialog.state === "ask" ? "secondary" : "ghost"
                iconName: "circle-alert"
                text: qsTr("It crashed")
                onClicked: dialog.health.answerHunt(true)
            }
            Button {
                objectName: "huntWorks"
                size: dialog.state === "ask" ? "md" : "sm"
                variant: dialog.state === "ask" ? "secondary" : "ghost"
                iconName: "check"
                text: qsTr("It worked")
                onClicked: dialog.health.answerHunt(false)
            }
        }
    }

    // ---- The end ------------------------------------------------------------------

    Column {
        visible: dialog.state === "found"
        width: parent.width
        spacing: 12

        Repeater {
            model: dialog.culprits

            Item {
                id: found

                required property var modelData
                // The file as the Content backend has it, so a newer version found meanwhile shows.
                readonly property var mod: dialog.content && modelData.fileId ? dialog.content.byId(modelData.fileId) : null

                width: parent.width
                height: Math.max(40, foundWords.height)

                Rectangle {
                    width: 40
                    height: 40
                    radius: 10
                    color: Theme.alpha(Theme.danger, 0.14)

                    Icon {
                        anchors.centerIn: parent
                        name: "bug"
                        size: 18
                        color: Theme.danger
                    }
                }
                Column {
                    id: foundWords
                    x: 52
                    width: parent.width - x
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        width: parent.width
                        text: found.modelData.name
                        role: "title"
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                    }
                    Label {
                        width: parent.width
                        text: [String(found.modelData.version || "").length > 0 ? qsTr("Version %1").arg(found.modelData.version) : "", found.modelData.file].filter(t => t.length > 0).join(", ")
                        role: "small"
                        color: Theme.textMuted
                    }
                    Label {
                        visible: found.mod !== null && String(found.mod.updateVersion || "").length > 0
                        width: parent.width
                        text: found.mod ? qsTr("%1 is out.").arg(found.mod.updateVersion) : ""
                        role: "small"
                        color: Theme.accentText
                    }
                }
            }
        }
        Label {
            width: parent.width
            text: dialog.culprits.length > 1 ? qsTr("The game crashes only when these are on together; turning either one off stops it. Every mod is back on for now.")
                                             : qsTr("With this one mod off, the game runs. Every mod is back on for now; keep it off and nothing else changes.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Label {
            visible: dialog.instance !== null && (dialog.instance.shareRole === "member" || dialog.instance.shareRole === "owner")
            width: parent.width
            text: dialog.instance && dialog.instance.shareRole === "member"
                  ? qsTr("This pack is the owner's: keeping a mod off lasts until their next update. The note tells them what to fix for everybody.")
                  : qsTr("Your friends get the change with your next push.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
        }
    }

    Label {
        visible: dialog.state === "wentAway" || dialog.state === "mixed" || dialog.state === "changed"
        width: parent.width
        text: dialog.state === "wentAway"
              ? qsTr("With every mod on, as it was when it crashed, the game ran. The crash may come and go by itself, or need something the tests did not do. Nothing was changed, and the other ways out are still on the crash.")
              : dialog.state === "mixed"
                ? qsTr("It crashed and did not crash with the same mods on, so the search cannot name a mod. A crash that comes and goes does that. Your mods are back the way they were.")
                : qsTr("%1, so what the tests found no longer holds. Every mod the search had switched off is back on.").arg(dialog.hunt ? dialog.hunt.changed : "")
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
    }

    // The search is over and a file would not go back on: said here, where the text above says they all did.
    Label {
        visible: dialog.over && text.length > 0
        width: parent.width
        text: dialog.hunt ? (dialog.hunt.note || "") : ""
        role: "small"
        color: Theme.warning
        wrapMode: Text.WordWrap
    }

    actions: [
        Button {
            objectName: "huntRestore"
            visible: dialog.state === "ready" || dialog.state === "ask" || dialog.state === "found"
            variant: "ghost"
            text: qsTr("Restore")
            tip: dialog.state === "found" ? qsTr("Ends the search and changes nothing") : qsTr("Ends the search and puts every mod back the way it was")
            onClicked: {
                dialog.health.stopHunt()
                dialog.close()
            }
        },
        Button {
            objectName: "huntNote"
            visible: dialog.state === "found" && dialog.instance !== null && dialog.instance.shareRole === "member"
            variant: "ghost"
            iconName: "clipboard-copy"
            text: qsTr("Copy a note")
            onClicked: dialog.health.copyNote()
        },
        Button {
            objectName: "huntReview"
            readonly property var mod: dialog.culprits.length === 1 && dialog.content ? dialog.content.byId(dialog.culprits[0].fileId || "") : null
            // Only where the review can be written: a mod from a site, played long enough.
            visible: dialog.state === "found" && mod !== null && String(mod.favoriteKey || "").length > 0 && Reviews.available && Reviews.revision >= 0
                     && Reviews.played({ id: mod.favoriteKey, type: "mod" }).left === 0
            variant: "ghost"
            iconName: "star"
            text: qsTr("Write a review")
            tip: qsTr("Opens your review of it, filled in. Nothing is sent before you save it. Every mod stays on.")
            onClicked: {
                const m = mod
                dialog.health.finishHunt("")
                dialog.close()
                dialog.reviewRequested(m)
            }
        },
        Button {
            objectName: "huntUpdate"
            readonly property var mod: dialog.culprits.length === 1 && dialog.content ? dialog.content.byId(dialog.culprits[0].fileId || "") : null
            visible: dialog.state === "found" && mod !== null && String(mod.updateVersion || "").length > 0
            variant: "ghost"
            iconName: "arrow-up"
            text: mod ? qsTr("Update to %1").arg(mod.updateVersion) : ""
            onClicked: {
                const m = mod
                dialog.health.finishHunt("")
                dialog.updateRequested(m)
                dialog.close()
            }
        },
        Button {
            objectName: "huntStart"
            visible: dialog.state === "intro"
            variant: "primary"
            iconName: "search"
            // The mods and what each needs have to be read before a test can be put together.
            readonly property bool reading: dialog.content !== null && dialog.content.loading
            text: reading ? qsTr("Reading the mods") : qsTr("Start")
            busy: reading
            enabled: dialog.modsOn >= 2 && !dialog.gameOpen && !reading
            onClicked: dialog.health.startHunt()
        },
        Button {
            objectName: "huntCopyAgain"
            visible: dialog.state === "ready" && dialog.copy === "failed"
            variant: "ghost"
            text: qsTr("Try again")
            onClicked: dialog.health.copyHuntWorlds()
        },
        Button {
            objectName: "huntWithoutCopy"
            visible: dialog.state === "ready" && dialog.copy === "failed"
            variant: "primary"
            text: qsTr("Go on without a copy")
            onClicked: dialog.health.huntWithoutCopy()
        },
        Button {
            objectName: "huntPlay"
            visible: dialog.state === "ready" && dialog.copy !== "failed"
            variant: "primary"
            iconName: "play"
            text: dialog.copy === "copying" ? qsTr("Copying your worlds") : qsTr("Play")
            busy: dialog.copy === "copying"
            enabled: dialog.copy !== "copying"
            onClicked: dialog.health.playHunt()
        },
        Button {
            objectName: "huntStopGame"
            visible: dialog.state === "testing" && !dialog.hunt.reading
            variant: "ghost"
            iconName: "square"
            text: qsTr("Stop the game")
            onClicked: Library.stop(dialog.instance)
        },
        Repeater {
            model: dialog.state === "found" ? dialog.culprits : []

            Button {
                required property var modelData
                required property int index
                objectName: "huntKeepOff" + (index > 0 ? index : "")
                variant: index === dialog.culprits.length - 1 ? "primary" : "secondary"
                text: dialog.culprits.length > 1 ? qsTr("Keep %1 off").arg(modelData.name) : qsTr("Keep it off")
                onClicked: {
                    // Finishing ends the search, and this button goes with it: what it needs is held first.
                    const d = dialog
                    const said = d.health.finishHunt(modelData.file)
                    d.close()
                    d.finished(said)
                }
            }
        },
        Button {
            objectName: "huntAgain"
            visible: dialog.state === "changed"
            variant: "ghost"
            text: qsTr("Start again")
            onClicked: {
                dialog.health.stopHunt()
                dialog.health.startHunt()
            }
        },
        Button {
            objectName: "huntClose"
            visible: dialog.state === "wentAway" || dialog.state === "mixed" || dialog.state === "changed"
            variant: "primary"
            text: qsTr("Close")
            onClicked: dialog.close()
        }
    ]
}

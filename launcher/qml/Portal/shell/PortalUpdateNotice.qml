import QtQuick
import Portal
import Portal.Backend
import "../settings/SettingsText.js" as Words

// Portal's own update, at the top of Notifications: a new version that is ready or out,
// its fetch, a version kept on purpose, a fetch that failed, or an update whose first start
// never opened. The same words and the same switch as Settings > General, from the same
// service, so the two never disagree.
Item {
    id: notice

    readonly property string phase: PortalUpdate.state
    readonly property bool hasVersion: PortalUpdate.version.length > 0
    readonly property bool shown: PortalUpdate.offered
                                  && (phase === "ready" || phase === "pinned" || phase === "unopened" || (phase === "failed" && PortalUpdate.goingBack)
                                      || (hasVersion && (phase === "out" || phase === "fetching" || phase === "failed")))
    readonly property bool playing: PortalUpdate.game !== "none"
    // PortalUpdate.exe puts updates in, from 2.2.0. Before it, the old updater fetches the whole version.
    readonly property bool helper: PortalUpdate.way === "helper"
    // The switch is there when there is something for it to do: PortalUpdate.exe's way fetches in
    // the background. The old updater fetches the whole version once asked, whatever it says.
    readonly property bool offersSwitch: helper && phase !== "pinned" && phase !== "unopened" && !PortalUpdate.goingBack
    // Back to the version before an update that did not open.
    readonly property bool back: PortalUpdate.goingBack
    // This version was handed to PortalUpdate.exe and did not go in: undone, or repaired by the installer.
    readonly property bool notIn: !back && PortalUpdate.notIn.length > 0 && PortalUpdate.notIn === PortalUpdate.version
                                  && (phase === "ready" || phase === "out" || phase === "fetching")

    readonly property string heading: phase === "unopened" ? qsTr("Portal %1 had trouble opening after the update").arg(PortalUpdate.running)
                                    : notIn ? qsTr("Portal %1 didn't go in").arg(PortalUpdate.version)
                                    : back && phase === "failed" ? qsTr("Going back to %1 did not come through").arg(PortalUpdate.pinned)
                                    : back && phase === "ready" ? qsTr("Ready to go back to %1").arg(PortalUpdate.version)
                                    : back && phase === "fetching" ? qsTr("Getting Portal %1 to go back").arg(PortalUpdate.version)
                                    : phase === "ready" ? qsTr("Portal %1 is ready").arg(PortalUpdate.version)
                                    : phase === "pinned" ? qsTr("On %1 by choice").arg(PortalUpdate.pinned.length > 0 ? PortalUpdate.pinned : PortalUpdate.running)
                                    : phase === "failed" ? qsTr("Portal %1 did not come through").arg(PortalUpdate.version)
                                    : phase === "fetching" ? qsTr("Getting Portal %1").arg(PortalUpdate.version)
                                    : qsTr("Portal %1 is out").arg(PortalUpdate.version)
    readonly property string body: phase === "unopened" ? qsTr("A start since the update closed before it opened. If it happens again, go back to %1 and stay there until a fixed version is out.").arg(PortalUpdate.backTo)
                                 : notIn ? PortalUpdate.repaired ? qsTr("Something went wrong halfway, so the installer repaired Portal. You're on %1.").arg(PortalUpdate.running)
                                         : qsTr("It was undone, so nothing on this PC changed. You're still on %1.").arg(PortalUpdate.running)
                                 : phase === "failed" ? qsTr("Nothing on this PC was changed. %1").arg(PortalUpdate.error)
                                 : back ? qsTr("You stay on it until you choose to go back to updates.")
                                 : phase === "pinned" ? qsTr("You chose to stay on this version, so Portal does not update. Go back to updates to get the newest one again.")
                                 : PortalUpdate.summary.length > 0 ? PortalUpdate.summary
                                 : qsTr("A newer version of Portal.")
    // When a ready update goes in, true to the switch and to whether Update was pressed.
    readonly property string whenLine: phase !== "ready" || playing || PortalUpdate.restartArmed || PortalUpdate.handedOver ? ""
                                     : PortalUpdate.error.length > 0 ? PortalUpdate.error
                                     : notIn ? qsTr("It goes in only when you try again.")
                                     : PortalUpdate.autoUpdate || PortalUpdate.requested ? qsTr("It goes in when you close Portal, or now with a restart.")
                                     : qsTr("It goes in when you restart Portal.")
    readonly property string fetchLine: {
        if (phase !== "fetching")
            return ""
        if (PortalUpdate.paused)
            return qsTr("Paused while you play. It goes on when the game closes.")
        if (PortalUpdate.total <= 0)
            return qsTr("Getting ready to fetch")
        const line = qsTr("%1 of %2").arg(Words.bytes(Math.max(1, PortalUpdate.done))).arg(Words.bytes(PortalUpdate.total))
        return PortalUpdate.speed > 0 ? qsTr("%1, %2/s").arg(line).arg(Words.bytes(PortalUpdate.speed)) : line
    }

    visible: shown
    width: parent ? parent.width : 0
    height: shown ? column.height + 16 : 0

    Accessible.role: Accessible.Grouping
    Accessible.name: heading
    Accessible.description: body

    Column {
        id: column
        x: 16
        y: 12
        width: parent.width - 32
        spacing: 10

        Row {
            width: parent.width
            spacing: 12

            Rectangle {
                width: 32
                height: 32
                radius: 8
                readonly property bool alarm: notice.phase === "failed" || notice.phase === "unopened" || notice.notIn
                color: alarm ? Theme.mix(Theme.raised, Theme.danger, 0.16) : Theme.accentWash

                Icon {
                    anchors.centerIn: parent
                    name: notice.phase === "unopened" || notice.notIn ? "triangle-alert" : notice.back ? "undo-2" : notice.phase === "pinned" ? "pin"
                        : notice.phase === "failed" ? "rotate-cw" : notice.phase === "fetching" ? "download" : "sparkles"
                    size: 16
                    color: parent.alarm ? Theme.danger : Theme.accentText
                }
            }
            Column {
                width: parent.width - 44
                spacing: 3

                Label {
                    objectName: "portalUpdateTitle"
                    width: parent.width
                    text: notice.heading
                    role: "strong"
                }
                Label {
                    objectName: "portalUpdateBody"
                    width: parent.width
                    text: notice.body
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    lineHeight: 1.15
                }
            }
        }

        // The fetch, on the notice itself.
        Column {
            visible: notice.phase === "fetching"
            x: 44
            width: parent.width - 44
            spacing: 6

            ProgressBar {
                objectName: "portalUpdateProgress"
                width: parent.width
                value: Math.max(0, PortalUpdate.progress)
                indeterminate: PortalUpdate.progress < 0 && !PortalUpdate.paused
                // Held, it keeps the accent, quieter: still on its way, not gone.
                tone: PortalUpdate.paused ? Theme.mix(Theme.line, Theme.accent, 0.45) : Theme.accent
                // A name that stays put, so a screen reader does not say it again at every percent.
                Accessible.name: qsTr("Getting Portal %1").arg(PortalUpdate.version)
                Accessible.description: notice.fetchLine
            }
            Label {
                objectName: "portalUpdateFetchLine"
                width: parent.width
                text: notice.fetchLine
                role: "small"
                tabular: true
                color: Theme.textDim
                wrapMode: Text.Wrap
            }
        }

        // When a ready update goes in, or why it did not.
        Label {
            objectName: "portalUpdateWhenLine"
            visible: notice.whenLine.length > 0
            x: 44
            width: parent.width - 44
            text: notice.whenLine
            role: "small"
            color: PortalUpdate.error.length > 0 ? Theme.danger : Theme.textDim
            wrapMode: Text.Wrap
        }
        // What waits on the game, said before and after the button is pressed. Without
        // PortalUpdate.exe, Update closes Portal for the old updater, so it waits for the game the same way.
        Label {
            objectName: "portalUpdateWaitLine"
            readonly property bool closes: notice.phase === "ready" || ((notice.phase === "out" || notice.phase === "failed") && !notice.helper)
            visible: closes && (notice.playing || PortalUpdate.restartArmed) && !PortalUpdate.handedOver
            x: 44
            width: parent.width - 44
            text: PortalUpdate.restartArmed && !notice.playing ? qsTr("Portal restarts as soon as it has finished opening.")
                : PortalUpdate.restartArmed ? (notice.phase === "ready" ? qsTr("Portal restarts once you close Minecraft.") : qsTr("Portal updates once you close Minecraft."))
                : notice.phase === "ready" ? qsTr("Minecraft is running. A restart waits until it closes.")
                : qsTr("Minecraft is running. Updating waits until it closes.")
            role: "small"
            color: PortalUpdate.restartArmed ? Theme.accentText : Theme.textDim
            wrapMode: Text.Wrap
        }
        Label {
            visible: PortalUpdate.leftToInstaller && notice.phase === "ready"
            x: 44
            width: parent.width - 44
            text: qsTr("The installer has Portal open now, so this waits for it.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.Wrap
        }
        Label {
            visible: (notice.phase === "out" || notice.phase === "failed") && !notice.helper && !notice.playing && !PortalUpdate.restartArmed
            x: 44
            width: parent.width - 44
            text: qsTr("Updating closes Portal while the new version goes in, then opens it again.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.Wrap
        }

        Row {
            // A ghost button's words sit in from its edge: alone in the row, it moves back so its
            // words line up with the text above.
            x: primary.visible || cancel.visible || stop.visible ? 44 : 44 - notes.leftPadding
            spacing: 8

            Button {
                id: primary
                objectName: "portalUpdateAction"
                visible: notice.phase !== "fetching" && !PortalUpdate.restartArmed && !PortalUpdate.handedOver
                // Staying on a version is a choice: going back is offered, not pressed on you.
                variant: notice.phase === "pinned" || notice.phase === "unopened" ? "secondary" : "primary"
                size: "sm"
                text: notice.notIn && notice.phase === "ready" ? qsTr("Try again")
                    : notice.phase === "ready" ? qsTr("Restart now")
                    : notice.phase === "unopened" ? qsTr("Go back to %1").arg(PortalUpdate.backTo)
                    : notice.phase === "pinned" ? qsTr("Go back to updates")
                    : notice.phase === "failed" ? qsTr("Try again")
                    : qsTr("Update")
                Accessible.name: notice.notIn && notice.phase === "ready" ? qsTr("Try putting in Portal %1 again").arg(PortalUpdate.version)
                               : notice.phase === "ready" && notice.back ? qsTr("Restart now to go back to Portal %1").arg(PortalUpdate.version)
                               : notice.phase === "ready" ? qsTr("Restart now to put in Portal %1").arg(PortalUpdate.version)
                               : notice.phase === "unopened" || notice.phase === "pinned" ? text
                               : notice.phase === "failed" ? qsTr("Try getting Portal %1 again").arg(PortalUpdate.version)
                               : qsTr("Update to Portal %1").arg(PortalUpdate.version)
                onClicked: {
                    if (notice.phase === "ready")
                        PortalUpdate.restartNow()
                    else if (notice.phase === "unopened")
                        PortalUpdate.goBack()
                    else if (notice.phase === "pinned")
                        PortalUpdate.unpin()
                    else
                        PortalUpdate.update()
                }
            }
            Button {
                id: keep
                objectName: "portalUpdateKeep"
                visible: notice.phase === "unopened"
                size: "sm"
                text: qsTr("Keep %1").arg(PortalUpdate.running)
                onClicked: PortalUpdate.keep()
            }
            Button {
                id: stop
                objectName: "portalUpdateStop"
                // A fetch you asked for with Update can be taken back; one the switch runs stops with the switch.
                visible: notice.phase === "fetching" && PortalUpdate.requested && !PortalUpdate.autoUpdate && !notice.back
                size: "sm"
                text: qsTr("Stop")
                Accessible.name: qsTr("Stop getting Portal %1").arg(PortalUpdate.version)
                onClicked: PortalUpdate.stopFetch()
            }
            Button {
                id: cancel
                objectName: "portalUpdateCancel"
                visible: PortalUpdate.restartArmed
                size: "sm"
                text: notice.phase === "ready" ? qsTr("Don't restart") : qsTr("Don't update")
                onClicked: PortalUpdate.cancelRestart()
            }
            Button {
                id: notes
                objectName: "portalUpdateNotes"
                visible: notice.phase !== "pinned" && notice.phase !== "unopened" && !notice.back && PortalUpdate.notesUrl.length > 0
                variant: "ghost"
                size: "sm"
                text: qsTr("What's new")
                readonly property bool here: PortalUpdate.nextNews.length > 0
                trailingIconName: here ? "" : "arrow-up-right"
                Accessible.name: here ? qsTr("What's new in Portal %1").arg(PortalUpdate.version) : qsTr("What's new in Portal %1, opens in your browser").arg(PortalUpdate.version)
                onClicked: here ? PortalUpdate.showNews("next") : App.openExternal(PortalUpdate.notesUrl)
            }
        }

        // The one switch, the same one Settings > General and the installer show.
        Item {
            visible: notice.offersSwitch
            width: parent.width
            height: 40

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
            Label {
                id: switchLabel
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 4
                width: parent.width - autoSwitch.width - 12
                text: qsTr("Update automatically")
                role: "small"
                color: Theme.textMuted

                TapHandler {
                    onTapped: PortalUpdate.autoUpdate = !PortalUpdate.autoUpdate
                }
            }
            Switch {
                id: autoSwitch
                objectName: "portalUpdateAutoSwitch"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 4
                quiet: true
                checked: PortalUpdate.autoUpdate
                Accessible.name: qsTr("Update automatically")
                Accessible.description: checked ? qsTr("New versions are fetched in the background and go in when Portal closes.")
                                                : qsTr("Portal tells you about a new version and waits for you.")
                // The value lives in the service: back to following it once the press is passed on.
                onToggled: {
                    PortalUpdate.autoUpdate = checked
                    checked = Qt.binding(() => PortalUpdate.autoUpdate)
                }
            }
        }
    }
}

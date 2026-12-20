import QtQuick
import Portal
import Portal.Backend
import "../settings/SettingsText.js" as Words

// Portal's own update, at the top of Notifications: a new version that is ready or out,
// its fetch, a version kept on purpose, or a fetch that failed. The same words and the
// same switch as Settings > General, from the same service, so the two never disagree.
Item {
    id: notice

    readonly property string phase: PortalUpdate.state
    readonly property bool hasVersion: PortalUpdate.version.length > 0
    readonly property bool shown: PortalUpdate.offered
                                  && (phase === "ready" || phase === "pinned"
                                      || (hasVersion && (phase === "out" || phase === "fetching" || phase === "failed")))
    readonly property bool playing: PortalUpdate.game !== "none"
    readonly property bool installer: PortalUpdate.way === "installer"
    // The switch is there when there is something for it to do: the installer fetches in the
    // background. The old updater fetches the whole version once asked, whatever it says.
    readonly property bool offersSwitch: installer && phase !== "pinned"

    readonly property string heading: phase === "ready" ? qsTr("Portal %1 is ready").arg(PortalUpdate.version)
                                    : phase === "pinned" ? qsTr("On %1 by choice").arg(PortalUpdate.pinned.length > 0 ? PortalUpdate.pinned : PortalUpdate.running)
                                    : phase === "failed" ? qsTr("Portal %1 did not come through").arg(PortalUpdate.version)
                                    : qsTr("Portal %1 is out").arg(PortalUpdate.version)
    readonly property string body: phase === "pinned" ? qsTr("You chose this version in the installer, so Portal stays on it. Go back to updates to get the newest one again.")
                                 : phase === "failed" ? qsTr("Nothing on this PC was changed. %1").arg(PortalUpdate.error)
                                 : PortalUpdate.summary.length > 0 ? PortalUpdate.summary
                                 : phase === "ready" ? qsTr("Fetched and checked. It goes in when you close Portal, or now with a restart.")
                                 : qsTr("A newer version of Portal.")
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
                color: notice.phase === "failed" ? Theme.mix(Theme.raised, Theme.danger, 0.16) : Theme.accentWash

                Icon {
                    anchors.centerIn: parent
                    name: notice.phase === "pinned" ? "pin" : notice.phase === "failed" ? "rotate-cw" : notice.phase === "fetching" ? "download" : "sparkles"
                    size: 16
                    color: notice.phase === "failed" ? Theme.danger : Theme.accentText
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
                tone: PortalUpdate.paused ? Theme.textDim : Theme.accent
                Accessible.name: PortalUpdate.paused ? qsTr("Fetch paused") : PortalUpdate.progress < 0 ? qsTr("Fetching") : qsTr("Fetched %1 percent").arg(Math.round(PortalUpdate.progress * 100))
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

        // What waits on the game, said before and after the button is pressed. Without the
        // installer, Update closes Portal for the old updater, so it waits for the game the same way.
        Label {
            objectName: "portalUpdateWaitLine"
            readonly property bool closes: notice.phase === "ready" || ((notice.phase === "out" || notice.phase === "failed") && !notice.installer)
            visible: closes && (notice.playing || PortalUpdate.restartArmed)
            x: 44
            width: parent.width - 44
            text: PortalUpdate.restartArmed ? (notice.phase === "ready" ? qsTr("Portal restarts once you close Minecraft.") : qsTr("Portal updates once you close Minecraft."))
                                            : notice.phase === "ready" ? qsTr("Minecraft is running. A restart waits until you close it.")
                                            : qsTr("Minecraft is running. Updating waits until you close it.")
            role: "small"
            color: PortalUpdate.restartArmed ? Theme.accentText : Theme.textDim
            wrapMode: Text.Wrap
        }
        Label {
            visible: (notice.phase === "out" || notice.phase === "failed") && !notice.installer && !notice.playing && !PortalUpdate.restartArmed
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
            x: primary.visible || cancel.visible ? 44 : 44 - notes.leftPadding
            spacing: 8

            Button {
                id: primary
                objectName: "portalUpdateAction"
                visible: notice.phase !== "fetching" && !PortalUpdate.restartArmed
                // Staying on a version is a choice: going back is offered, not pressed on you.
                variant: notice.phase === "pinned" ? "secondary" : "primary"
                size: "sm"
                text: notice.phase === "ready" ? qsTr("Restart now")
                    : notice.phase === "pinned" ? qsTr("Go back to updates")
                    : notice.phase === "failed" ? qsTr("Try again")
                    : qsTr("Update")
                Accessible.name: notice.phase === "ready" ? qsTr("Restart now to put in Portal %1").arg(PortalUpdate.version)
                               : notice.phase === "pinned" ? text
                               : qsTr("%1 to Portal %2").arg(text).arg(PortalUpdate.version)
                onClicked: {
                    if (notice.phase === "ready")
                        PortalUpdate.restartNow()
                    else if (notice.phase === "pinned")
                        PortalUpdate.unpin()
                    else
                        PortalUpdate.update()
                }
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
                visible: notice.phase !== "pinned" && PortalUpdate.notesUrl.length > 0
                variant: "ghost"
                size: "sm"
                text: qsTr("What's new")
                trailingIconName: "arrow-up-right"
                Accessible.name: qsTr("What's new in Portal %1, opens in your browser").arg(PortalUpdate.version)
                onClicked: App.openExternal(PortalUpdate.notesUrl)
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

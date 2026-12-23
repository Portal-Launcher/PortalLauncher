import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("General")
    intro: qsTr("How Portal itself behaves: the language it speaks, how it updates, and what happens when you play.")

    readonly property var more: SettingsUi.more

    function languageName(code) {
        const hit = Settings.languages.find(l => l.code === code)
        return hit ? hit.name : code
    }

    SettingsGroup {
        title: qsTr("Language and region")

        SettingsSelectRow {
            id: languageRow
            label: qsTr("Language")
            description: qsTr("The language Portal speaks, switched as soon as you pick one. Minecraft keeps its own language setting.")
                + (Settings.languagesLeftOut ? " " + qsTr("Languages this system has no font for are left out. Noto Sans CJK adds Chinese, Japanese and Korean.") : "")
            keywords: "translation locale language english deutsch français español português русский 中文 日本語 한국어"
            store: Settings
            settingKey: "language"
            selectName: "languageSelect"
            selectWidth: 250
            searchable: true
            searchPlaceholder: qsTr("Search languages")
            options: Settings.languages.map(l => ({ value: l.code, label: l.name }))
            onPicked: code => {
                const before = languageRow.previous
                languageRow.previous = code
                if (before !== code)
                    SettingsUi.offerUndo(qsTr("Language set to %1").arg(pane.languageName(code)), () => {
                        Settings.language = before
                        languageRow.previous = before
                    })
            }

            property string previous: Settings.language
        }

        SettingsToggleRow {
            label: (Qt.platform.os === "windows" ? qsTr("Dates and numbers the way Windows writes them") : qsTr("Dates and numbers the way your system writes them"))
            description: (Qt.platform.os === "windows" ? qsTr("Off, they follow the language above. On, they follow your region in Windows, such as 24 hour clocks or a comma before decimals.") : qsTr("Off, they follow the language above. On, they follow the region in your system's settings, such as 24 hour clocks or a comma before decimals."))
            keywords: "locale region format date time number decimal system clock"
            store: pane.more
            settingKey: "systemLocale"
            switchName: "systemLocaleSwitch"
        }
    }

    SettingsGroup {
        title: qsTr("Updates")

        // The version on this PC and what is next for it: the same state, words and actions as
        // the notice in Notifications, from the one service the installer shares.
        SettingRow {
            id: updateRow
            objectName: "portalVersionRow"

            readonly property string phase: PortalUpdate.state
            readonly property string next: PortalUpdate.version
            readonly property bool playing: PortalUpdate.game !== "none"
            readonly property bool helper: PortalUpdate.way === "helper"
            readonly property bool back: PortalUpdate.goingBack
            readonly property bool notIn: !back && PortalUpdate.notIn.length > 0 && PortalUpdate.notIn === next
                                          && (phase === "ready" || phase === "out" || phase === "fetching")

            label: phase === "unopened" ? qsTr("Portal %1 had trouble opening after the update").arg(PortalUpdate.running)
                 : notIn ? qsTr("Portal %1 didn't go in").arg(next)
                 : back && phase === "failed" ? qsTr("Going back to %1 did not come through").arg(PortalUpdate.pinned)
                 : back && phase === "ready" ? qsTr("Ready to go back to %1").arg(next)
                 : back && phase === "fetching" ? qsTr("Getting Portal %1 to go back").arg(next)
                 : phase === "ready" ? qsTr("Portal %1 is ready").arg(next)
                 : phase === "fetching" && next.length > 0 ? qsTr("Getting Portal %1").arg(next)
                 : phase === "out" && next.length > 0 ? qsTr("Portal %1 is out").arg(next)
                 : phase === "pinned" ? qsTr("On %1 by choice").arg(PortalUpdate.pinned.length > 0 ? PortalUpdate.pinned : PortalUpdate.running)
                 : phase === "failed" && next.length > 0 ? qsTr("Portal %1 did not come through").arg(next)
                 : qsTr("Portal %1").arg(PortalUpdate.running)
            searchName: qsTr("Check for updates")
            answers: qsTr("what version do i have; is portal up to date; update portal; new version")
            description: phase === "unopened" ? qsTr("A start since the update closed before it opened. If it happens again, go back to %1 and stay there until a fixed version is out.").arg(PortalUpdate.backTo)
                       : notIn && PortalUpdate.repaired ? qsTr("Something went wrong halfway, so the installer repaired Portal. You're on %1.").arg(PortalUpdate.running)
                       : notIn ? qsTr("It was undone, so nothing on this PC changed. You're still on %1.").arg(PortalUpdate.running)
                       : back && phase === "failed" ? qsTr("Nothing on this PC was changed.")
                       : back ? qsTr("You stay on it until you choose to go back to updates.")
                       : phase === "pinned" ? qsTr("You chose to stay on this version, so Portal does not update.")
                       : phase === "failed" && next.length > 0 ? qsTr("Nothing on this PC was changed. Try again now, or Portal tries by itself at its next check.")
                       : (phase === "ready" || phase === "out" || phase === "fetching") && PortalUpdate.summary.length > 0 ? PortalUpdate.summary
                       : phase === "ready" ? qsTr("Fetched and checked.")
                       : phase === "out" || phase === "fetching" ? qsTr("A newer version of Portal.")
                       : PortalUpdate.runsEarly ? qsTr("An early version of Portal, for testers.") : qsTr("The version of Portal on this PC.")
            keywords: "update version new release install check upgrade restart latest current"
            present: Settings.has.updates === true

            Button {
                objectName: "portalVersionNotes"
                visible: !updateRow.back && updateRow.next.length > 0 && PortalUpdate.notesUrl.length > 0
                         && (updateRow.phase === "ready" || updateRow.phase === "out" || updateRow.phase === "fetching")
                variant: "ghost"
                text: qsTr("What's new")
                trailingIconName: "arrow-up-right"
                Accessible.name: qsTr("What's new in Portal %1, opens in your browser").arg(updateRow.next)
                onClicked: App.openExternal(PortalUpdate.notesUrl)
            }
            Button {
                objectName: "updateButton"
                readonly property bool waiting: updateRow.phase === "ready" || updateRow.phase === "out" || (updateRow.phase === "failed" && updateRow.next.length > 0)
                visible: updateRow.phase !== "fetching" && !PortalUpdate.restartArmed && !PortalUpdate.handedOver
                variant: waiting ? "primary" : "secondary"
                busy: updateRow.phase === "checking"
                enabled: updateRow.phase !== "checking"
                iconName: updateRow.phase === "out" ? "download" : ""
                text: updateRow.notIn && updateRow.phase === "ready" ? qsTr("Try again")
                    : updateRow.phase === "ready" ? qsTr("Restart now")
                    : updateRow.phase === "unopened" ? qsTr("Go back to %1").arg(PortalUpdate.backTo)
                    : updateRow.phase === "out" ? qsTr("Update")
                    : updateRow.phase === "pinned" ? qsTr("Go back to updates")
                    : updateRow.phase === "failed" ? qsTr("Try again")
                    : updateRow.phase === "checking" ? qsTr("Checking")
                    : qsTr("Check now")
                Accessible.name: updateRow.phase === "ready" && updateRow.back ? qsTr("Restart now to go back to Portal %1").arg(updateRow.next)
                               : updateRow.notIn && updateRow.phase === "ready" ? qsTr("Try putting in Portal %1 again").arg(updateRow.next)
                               : updateRow.phase === "ready" ? qsTr("Restart now to put in Portal %1").arg(updateRow.next)
                               : updateRow.phase === "out" ? qsTr("Update to Portal %1").arg(updateRow.next)
                               : updateRow.phase === "failed" && updateRow.next.length > 0 ? qsTr("Try getting Portal %1 again").arg(updateRow.next)
                               : updateRow.phase === "checking" || updateRow.phase === "idle" || updateRow.phase === "current" || updateRow.phase === "failed" ? qsTr("Check for a newer version of Portal")
                               : text
                onClicked: {
                    if (updateRow.phase === "ready")
                        PortalUpdate.restartNow()
                    else if (updateRow.phase === "unopened")
                        PortalUpdate.goBack()
                    else if (updateRow.phase === "out")
                        PortalUpdate.update()
                    else if (updateRow.phase === "pinned")
                        PortalUpdate.unpin()
                    else if (updateRow.phase === "failed" && updateRow.next.length > 0)
                        PortalUpdate.update()
                    else
                        PortalUpdate.check()
                }
            }
            Button {
                objectName: "updateCancelRestart"
                visible: PortalUpdate.restartArmed
                text: updateRow.phase === "ready" ? qsTr("Don't restart") : qsTr("Don't update")
                onClicked: PortalUpdate.cancelRestart()
            }
            Button {
                objectName: "updateKeep"
                visible: updateRow.phase === "unopened"
                text: qsTr("Keep %1").arg(PortalUpdate.running)
                onClicked: PortalUpdate.keep()
            }
            Button {
                objectName: "updateStop"
                visible: updateRow.phase === "fetching" && PortalUpdate.requested && !PortalUpdate.autoUpdate && !updateRow.back
                text: qsTr("Stop")
                Accessible.name: qsTr("Stop getting Portal %1").arg(updateRow.next)
                onClicked: PortalUpdate.stopFetch()
            }

            below: [
                Column {
                    visible: updateRow.phase === "fetching"
                    width: parent ? parent.width : 0
                    spacing: 6

                    ProgressBar {
                        objectName: "portalVersionProgress"
                        width: Math.min(parent.width, 420)
                        value: Math.max(0, PortalUpdate.progress)
                        indeterminate: PortalUpdate.progress < 0 && !PortalUpdate.paused
                        tone: PortalUpdate.paused ? Theme.mix(Theme.line, Theme.accent, 0.45) : Theme.accent
                        Accessible.name: qsTr("Getting Portal %1").arg(updateRow.next)
                    }
                }
            ]

            notes: [
                SettingsNote {
                    visible: updateRow.phase === "idle" || updateRow.phase === "checking" || updateRow.phase === "current"
                    busy: updateRow.phase === "checking"
                    tone: updateRow.phase === "current" ? "good" : "plain"
                    iconName: updateRow.phase === "current" ? "check" : "clock"
                    text: updateRow.phase === "checking" ? qsTr("Looking for a newer version.")
                        : updateRow.phase === "current" ? (PortalUpdate.lastCheck > 0 ? qsTr("You are up to date. Checked %1.").arg(Format.agoInside(PortalUpdate.lastCheck)) : qsTr("You are up to date."))
                        : PortalUpdate.lastCheck > 0 ? qsTr("Last checked %1.").arg(Format.agoInside(PortalUpdate.lastCheck)) : qsTr("Not checked yet.")
                },
                SettingsNote {
                    // The version on this PC stays said while a newer one is offered.
                    visible: updateRow.phase === "ready" || updateRow.phase === "out" || updateRow.phase === "fetching" || (updateRow.phase === "failed" && updateRow.next.length > 0)
                    iconName: "info"
                    text: PortalUpdate.lastCheck > 0 ? qsTr("You have Portal %1. Checked %2.").arg(PortalUpdate.running).arg(Format.agoInside(PortalUpdate.lastCheck))
                                                     : qsTr("You have Portal %1.").arg(PortalUpdate.running)
                },
                SettingsNote {
                    visible: updateRow.phase === "fetching"
                    iconName: PortalUpdate.paused ? "pause" : "download"
                    text: PortalUpdate.paused ? qsTr("Paused while you play. It goes on when the game closes.")
                        : PortalUpdate.total > 0 ? qsTr("Fetching %1 of %2.").arg(SettingsText.bytes(Math.max(1, PortalUpdate.done))).arg(SettingsText.bytes(PortalUpdate.total))
                        : qsTr("Getting ready to fetch.")
                },
                SettingsNote {
                    // When a ready update goes in, true to the switch and to whether Update was pressed.
                    visible: updateRow.phase === "ready" && !updateRow.playing && !PortalUpdate.restartArmed && !PortalUpdate.handedOver
                             && PortalUpdate.error.length === 0
                    iconName: "rotate-cw"
                    text: updateRow.notIn ? qsTr("It goes in only when you try again.")
                        : PortalUpdate.autoUpdate || PortalUpdate.requested ? qsTr("It goes in when you close Portal, or now with a restart.")
                        : qsTr("It goes in when you restart Portal.")
                },
                SettingsNote {
                    visible: PortalUpdate.leftToInstaller && updateRow.phase === "ready"
                    iconName: "info"
                    text: qsTr("The installer has Portal open now, so this waits for it.")
                },
                SettingsNote {
                    readonly property bool closes: updateRow.phase === "ready" || ((updateRow.phase === "out" || updateRow.phase === "failed") && !updateRow.helper)
                    visible: closes && (updateRow.playing || PortalUpdate.restartArmed) && !PortalUpdate.handedOver
                    iconName: updateRow.playing ? "gamepad-2" : "clock"
                    text: PortalUpdate.restartArmed && !updateRow.playing ? qsTr("Portal restarts as soon as it has finished opening.")
                        : PortalUpdate.restartArmed ? (updateRow.phase === "ready" ? qsTr("Portal restarts once you close Minecraft.") : qsTr("Portal updates once you close Minecraft."))
                        : updateRow.phase === "ready" ? qsTr("Minecraft is running. A restart waits until it closes.")
                        : qsTr("Minecraft is running. Updating waits until it closes.")
                },
                SettingsNote {
                    visible: (updateRow.phase === "out" || updateRow.phase === "failed") && !updateRow.helper && !updateRow.playing && !PortalUpdate.restartArmed
                    iconName: "info"
                    text: qsTr("Updating closes Portal while the new version goes in, then opens it again. Your instances are not touched.")
                },
                SettingsNote {
                    // What went wrong; on a ready update, why Restart now did not go.
                    visible: (updateRow.phase === "failed" || updateRow.phase === "ready") && PortalUpdate.error.length > 0
                    tone: "danger"
                    text: PortalUpdate.error
                }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Update automatically")
            answers: qsTr("auto update; automatic updates; turn off update checks; stop updating by itself; update in the background")
            description: PortalUpdate.state === "pinned" || PortalUpdate.goingBack ? qsTr("Waits while you stay on %1 by choice, and turns back on when you go back to updates.").arg(PortalUpdate.pinned)
                       : Settings.autoUpdate ? qsTr("New versions are fetched in the background while no game runs, and go in when you close Portal. The installer shows this same switch.")
                       : qsTr("Off, Portal still looks every few hours and tells you when a new version is out, then waits for you.")
            keywords: "automatic auto update check checks background download install startup notify silent often interval quiet"
            present: Settings.has.updates === true && PortalUpdate.way === "helper"
            dim: PortalUpdate.state === "pinned" || PortalUpdate.goingBack
            store: Settings
            settingKey: "autoUpdate"
            switchName: "autoUpdateSwitch"
        }

        // A build without an updater program asks GitHub what the newest release is.
        // Built from source on this PC, updating means running the upgrade script; on a
        // Mac (no Sparkle feed yet) it means downloading the new disk image.
        SettingRow {
            id: sourceRow
            objectName: "sourceUpdateRow"

            readonly property string phase: SourceUpdate.state
            readonly property bool download: SourceUpdate.way === "download"

            present: SourceUpdate.offered
            label: phase === "available" ? qsTr("Portal %1 is out").arg(SourceUpdate.latest)
                 : download ? qsTr("Check for updates") : qsTr("Check for a newer release")
            description: download ? qsTr("You have Portal %1. A new version comes as a disk image: open it and drag Portal Launcher into Applications to replace this one.").arg(SourceUpdate.running)
                                  : qsTr("This Portal was built from source on this PC, from version %1. Updating runs your upgrade script, which builds it again from the newest release.").arg(SourceUpdate.running)
            keywords: "update source build rebuild upgrade script github release check developer version new download disk image"

            Button {
                objectName: "sourceUpdateButton"
                variant: sourceRow.phase === "available" ? "primary" : "secondary"
                busy: sourceRow.phase === "checking"
                enabled: sourceRow.phase !== "checking"
                iconName: sourceRow.phase === "available" ? (sourceRow.download ? "download" : "hammer") : ""
                text: sourceRow.phase === "available" ? (sourceRow.download ? qsTr("Download") : qsTr("Rebuild now"))
                    : sourceRow.phase === "failed" ? qsTr("Try again")
                    : qsTr("Check now")
                onClicked: sourceRow.phase === "available" ? SourceUpdate.rebuild() : SourceUpdate.check()
            }

            notes: [
                SettingsNote {
                    visible: sourceRow.phase === "checking"
                    busy: true
                    text: qsTr("Asking GitHub for the newest release.")
                },
                SettingsNote {
                    visible: sourceRow.phase === "current"
                    tone: "good"
                    text: qsTr("You are on the newest release. Checked just now.")
                },
                SettingsNote {
                    visible: sourceRow.phase === "available"
                    iconName: "info"
                    text: sourceRow.download ? qsTr("The disk image downloads in your browser. Quit Portal before you replace it. Your instances are not touched.")
                                             : qsTr("Rebuilding closes Portal and takes roughly 5 to 20 minutes. Portal opens again by itself when the new build is ready. Your instances are not touched.")
                },
                SettingsNote {
                    visible: sourceRow.phase === "failed"
                    tone: "danger"
                    text: SourceUpdate.error
                }
            ]
        }

        SettingRow {
            objectName: "chooseVersionRow"
            label: qsTr("Choose another version")
            answers: qsTr("downgrade portal; go back to an older version; roll back; install a different version")
            description: qsTr("Opens the installer, to move to an older or newer version and stay on it. Older versions miss the security fixes made since.")
            keywords: "downgrade rollback older previous version pin keep installer change"
            present: Settings.has.updates === true && PortalUpdate.installer

            Button {
                objectName: "chooseVersionButton"
                text: qsTr("Choose another version\u2026")
                onClicked: PortalUpdate.chooseVersion()
            }

            // An older Portal does not know the sealed file, and finds the accounts without their sign-ins.
            notes: SettingsNote {
                visible: Accounts.count > 0 && (Accounts.signInKeeping === "sealed" || Accounts.signInKeeping === "unopened")
                text: qsTr("An older Portal asks you to sign in again. The sign-ins you have now stay here for when you come back to this version.")
            }
        }

        SettingRow {
            id: repairRow
            objectName: "repairRow"
            label: qsTr("Repair Portal")
            answers: qsTr("portal is broken; fix portal; reinstall portal; missing files")
            description: qsTr("The installer checks every file of Portal and fetches the ones that are broken or missing. Portal closes while it works. Your instances and settings are not touched.")
            keywords: "repair fix broken reinstall verify files corrupt missing installer"
            present: Settings.has.updates === true && PortalUpdate.installer

            Button {
                objectName: "repairButton"
                text: qsTr("Repair Portal")
                enabled: PortalUpdate.game === "none"
                onClicked: PortalUpdate.repair()
            }

            notes: [
                SettingsNote {
                    visible: PortalUpdate.game !== "none"
                    iconName: "gamepad-2"
                    text: qsTr("Close Minecraft first: a repair closes Portal.")
                }
            ]
        }
    }

    // Only for testers: who has the badge picks which versions that are not finished come to this Portal.
    SettingsGroup {
        id: early
        objectName: "earlyVersions"
        readonly property bool open: Settings.has.updates === true && PortalUpdate.tester
        // The tests that are running, and one that was picked while nothing new of it is out. As text first: a list that
        // says the same as before leaves the switches as they are.
        readonly property string said: JSON.stringify(PortalUpdate.tests.concat(PortalUpdate.picked.filter(name => !PortalUpdate.tests.some(t => t.name === name))
                                                                                             .map(name => ({ name: name, version: "", about: "", at: 0 }))))
        readonly property var tests: JSON.parse(said)
        function called(name) { return name === "beta" ? qsTr("Next version") : name.charAt(0).toUpperCase() + name.slice(1) }

        title: qsTr("Early versions")
        caption: open ? qsTr("You test Portal, so you can choose what comes early. Early versions can break: back up worlds you care about.") : ""

        SettingsToggleRow {
            objectName: "earlyVersionsRow"
            label: qsTr("Every early version")
            searchName: qsTr("Early versions")
            answers: qsTr("update channel; beta updates; get new versions early; preview builds; test portal")
            description: qsTr("Whatever came out last, from any test.")
            keywords: "release preview version beta stable tester test channel update"
            present: early.open
            checked: PortalUpdate.everyEarly
            switchName: "everyEarlySwitch"
            onFlipped: on => PortalUpdate.everyEarly = on

            notes: [
                SettingsNote {
                    visible: early.tests.length === 0
                    iconName: "info"
                    text: qsTr("No test is running right now.")
                },
                SettingsNote {
                    visible: PortalUpdate.picked.length > 1
                    iconName: "info"
                    text: qsTr("Portal runs one version at a time: of the tests you pick, the one that came out last.")
                },
                SettingsNote {
                    visible: PortalUpdate.runsEarly && !PortalUpdate.everyEarly && PortalUpdate.picked.length === 0
                    iconName: "info"
                    text: qsTr("You're on %1, an early version, and stay on it until a newer finished one is out. To leave it now, choose another version above.").arg(PortalUpdate.running)
                }
            ]
        }

        Repeater {
            model: early.tests

            SettingsToggleRow {
                required property var modelData
                label: early.called(modelData.name)
                searchName: qsTr("Tests of Portal")
                description: modelData.version.length === 0 ? qsTr("Nothing new of this test is out. When the finished version comes, you get it.") : modelData.about
                // Of several, the last one out is the one you get.
                sideText: modelData.at > 0 ? qsTr("%1, %2").arg(modelData.version).arg(Format.agoInside(modelData.at)) : modelData.version
                present: early.open
                checked: PortalUpdate.everyEarly || PortalUpdate.picked.indexOf(modelData.name) >= 0
                switchName: "earlySwitch-" + modelData.name
                onFlipped: on => PortalUpdate.pick(modelData.name, on)
            }
        }
    }

    SettingsGroup {
        title: qsTr("Opening and playing")

        SettingsChoiceRow {
            label: qsTr("Double-clicking an instance")
            description: qsTr("Play starts the game straight away. Open shows the instance page first.")
            keywords: "double click launch library"
            present: Settings.has.doubleClick === true
            store: Settings
            settingKey: "doubleClickAction"
            choiceName: "doubleClickChoice"
            options: [
                { value: "play", label: qsTr("Play"), icon: "play" },
                { value: "open", label: qsTr("Open"), icon: "panel-right-open" }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Close Portal when the game starts")
            description: qsTr("Portal quits once Minecraft is up. Friends, sharing and settings sync pause until you open it again.")
            keywords: "quit exit launch close launcher"
            store: Settings
            settingKey: "closeWhenGameStarts"
            switchName: "closeOnLaunchSwitch"
        }

        SettingsToggleRow {
            label: qsTr("Close Portal when the game ends")
            description: qsTr("Portal quits by itself once you leave Minecraft, so nothing is left running in the background.")
            keywords: "quit exit stop game closed after close launcher"
            store: pane.more
            settingKey: "quitWhenGameEnds"
        }

        SettingsToggleRow {
            label: qsTr("Keep track of play time")
            answers: qsTr("play time; count my hours")
            // The number Statistics leads with; under an hour there is nothing worth saying yet.
            readonly property real played: (People.life.total || 0) >= 3600 && !People.life.shared ? People.life.total : Settings.totalPlayTime
            description: (played >= 3600 ? qsTr("%1 hours so far, across every instance that counts. ").arg(Format.hours(played)) : "")
                         + qsTr("Portal counts the hours you play each instance and shows them on its page. Off, the counters stop where they are.")
            keywords: "playtime hours time played record statistics total"
            store: pane.more
            settingKey: "recordPlayTime"
        }
    }
}

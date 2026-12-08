import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

SettingsSection {
    id: pane

    title: qsTr("General")
    intro: qsTr("How Portal itself behaves: the language it speaks, how it updates, and what happens when you play.")

    readonly property var more: SettingsUi.more

    function languageName(code) {
        const hit = Settings.languages.find(l => l.code === code)
        return hit ? hit.name : code
    }

    // The version, the hours played and the language, before any row.
    facts: SettingsFacts {
        SettingsFact {
            label: qsTr("Version")
            value: App.version
            display: App.version.length <= 10
            detail: Settings.updateState === "available" ? qsTr("Portal %1 is out").arg(Settings.updateVersion)
                  : Settings.updateState === "current" ? qsTr("Up to date")
                  : Settings.lastUpdateCheck > 0 ? qsTr("Checked %1").arg(Format.ago(Settings.lastUpdateCheck).toLowerCase()) : ""
            valueColor: Settings.updateState === "available" ? Theme.accentText : Theme.text
        }
        SettingsFact {
            label: qsTr("Played")
            value: Settings.totalPlayTime >= 3600 ? Format.hours(Settings.totalPlayTime) : ""
            detail: pane.more !== null && pane.more.recordPlayTime === false ? qsTr("hours. Not counting right now") : qsTr("hours across every instance")
        }
        SettingsFact {
            label: qsTr("Language")
            display: false
            value: pane.languageName(Settings.language)
            detail: Settings.languages.length > 1 ? qsTr("%1 to pick from").arg(Settings.languages.length) : ""
        }
    }

    SettingsGroup {
        title: qsTr("Language and region")

        SettingsSelectRow {
            id: languageRow
            label: qsTr("Language")
            description: qsTr("The language Portal speaks, switched as soon as you pick one. Minecraft keeps its own language setting.")
            keywords: "translation locale english deutsch francais espanol"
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
            label: qsTr("Dates and numbers the way Windows writes them")
            description: qsTr("Off, they follow the language above. On, they follow your region in Windows, such as 24 hour clocks or a comma before decimals.")
            keywords: "locale region format date time number decimal system clock"
            store: pane.more
            settingKey: "systemLocale"
            switchName: "systemLocaleSwitch"
        }
    }

    SettingsGroup {
        title: qsTr("Updates")

        SettingsChoiceRow {
            label: qsTr("Update channel")
            answers: qsTr("beta updates; get new versions early; preview builds")
            description: qsTr("Stable gets finished releases. Beta gets new features a few weeks early and can have rough edges.")
            keywords: "release preview version beta stable"
            present: Settings.has.updates === true
            store: Settings
            settingKey: "updateChannel"
            choiceName: "updateChannel"
            options: [
                { value: "stable", label: qsTr("Stable") },
                { value: "beta", label: qsTr("Beta") }
            ]
        }

        SettingRow {
            id: updateRow

            readonly property string phase: Settings.updateState

            label: phase === "available" ? qsTr("Portal %1 is available").arg(Settings.updateVersion)
                 : qsTr("Check for updates")
            description: phase === "available" ? (Settings.updateSummary.length > 0 ? Settings.updateSummary : qsTr("You have Portal %1.").arg(App.version))
                       : qsTr("You have Portal %1.").arg(App.version)
            keywords: "update version new release install check upgrade"
            present: Settings.has.updates === true

            Button {
                objectName: "updateButton"
                variant: updateRow.phase === "available" ? "primary" : "secondary"
                busy: updateRow.phase === "checking"
                iconName: updateRow.phase === "available" ? "download" : ""
                text: updateRow.phase === "available" ? qsTr("Install")
                    : updateRow.phase === "failed" ? qsTr("Try again")
                    : qsTr("Check now")
                onClicked: {
                    if (updateRow.phase === "available")
                        Settings.installUpdate()
                    else
                        Settings.checkForUpdates()
                }
            }

            notes: [
                SettingsNote {
                    visible: updateRow.phase === "idle" || updateRow.phase === "checking"
                    busy: updateRow.phase === "checking"
                    iconName: "clock"
                    text: updateRow.phase === "checking" ? qsTr("Looking for a newer version.") : Settings.lastUpdateCheck > 0 ? qsTr("Last checked %1.").arg(Format.ago(Settings.lastUpdateCheck).toLowerCase()) : qsTr("Not checked yet.")
                },
                SettingsNote {
                    visible: updateRow.phase === "current"
                    tone: "good"
                    text: qsTr("You are up to date. Checked just now.")
                },
                SettingsNote {
                    visible: updateRow.phase === "available"
                    iconName: "info"
                    text: qsTr("Installing closes Portal. The updater downloads the new version, puts it in place and starts Portal again. Your instances are not touched.")
                },
                SettingsNote {
                    visible: updateRow.phase === "failed"
                    tone: "danger"
                    text: Settings.updateError
                }
            ]
        }

        // A build made from source on this PC has no updater program. It asks GitHub
        // what the newest release is, and updating means running the upgrade script.
        SettingRow {
            id: sourceRow
            objectName: "sourceUpdateRow"

            readonly property string phase: SourceUpdate.state

            present: SourceUpdate.offered
            label: phase === "available" ? qsTr("Portal %1 is out").arg(SourceUpdate.latest) : qsTr("Check for a newer release")
            description: qsTr("This Portal was built from source on this PC, from version %1. Updating runs your upgrade script, which builds it again from the newest release.").arg(SourceUpdate.running)
            keywords: "update source build rebuild upgrade script github release check developer version new"

            Button {
                objectName: "sourceUpdateButton"
                variant: sourceRow.phase === "available" ? "primary" : "secondary"
                busy: sourceRow.phase === "checking"
                enabled: sourceRow.phase !== "checking"
                iconName: sourceRow.phase === "available" ? "hammer" : ""
                text: sourceRow.phase === "available" ? qsTr("Rebuild now")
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
                    text: qsTr("Rebuilding closes Portal and takes roughly 5 to 20 minutes. Portal opens again by itself when the new build is ready. Your instances are not touched.")
                },
                SettingsNote {
                    visible: sourceRow.phase === "failed"
                    tone: "danger"
                    text: SourceUpdate.error
                }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Check for updates by itself")
            description: Settings.checkUpdatesOnStart ? qsTr("Portal looks for a new version every so often while it is open. Nothing is installed without asking you.")
                                                      : qsTr("Off, Portal only looks when you press Check now.")
            keywords: "automatic update check startup background notify"
            present: Settings.has.updateAuto === true
            store: Settings
            settingKey: "checkUpdatesOnStart"
            switchName: "autoUpdateSwitch"
        }

        SettingsNumberRow {
            label: qsTr("How often to look")
            description: Settings.checkUpdatesOnStart ? qsTr("Hours between two checks. Portal also looks once when it starts, if that much time has passed.")
                                                       : qsTr("Only used while Portal checks for updates by itself.")
            keywords: "update check interval hours frequency often daily"
            present: Settings.has.updateInterval === true
            store: Settings
            settingKey: "updateIntervalHours"
            from: 1
            to: 168
            unit: qsTr("hours")
            dim: !Settings.checkUpdatesOnStart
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
            description: qsTr("Portal counts the hours you play each instance and shows them on its page. Off, the counters stop where they are.")
            keywords: "playtime hours time played record statistics total"
            store: pane.more
            settingKey: "recordPlayTime"
        }
    }
}

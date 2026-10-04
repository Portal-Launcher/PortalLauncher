import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("General")
    intro: qsTr("How Portal itself behaves: its language, its updates, and where it keeps your instances.")
    legacyPage: "launcher-settings"

    function languageName(code) {
        const hit = Settings.languages.find(l => l.code === code)
        return hit ? hit.name : code
    }

    SettingsGroup {
        title: qsTr("Language and updates")

        SettingsSelectRow {
            id: languageRow
            label: qsTr("Language")
            description: qsTr("The language Portal speaks, switched as soon as you pick one. Minecraft keeps its own language setting.")
            keywords: "translation locale english deutsch"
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

        SettingsChoiceRow {
            label: qsTr("Update channel")
            description: qsTr("Stable gets finished releases. Beta gets new features a few weeks early and can have rough edges.")
            keywords: "release preview version"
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
            keywords: "update version new release install check"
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

        // A copy built from source updates through its own script, which still asks in the classic dialogs.
        SettingRow {
            label: qsTr("Check for updates")
            description: qsTr("You have Portal %1. This copy was built from source and updates through its own script.").arg(App.version)
            keywords: "update version new release install check"
            present: Settings.has.updateClassic === true

            Button {
                objectName: "updateClassicButton"
                text: qsTr("Check now")
                trailingIconName: "arrow-up-right"
                tip: qsTr("Opens the classic update check")
                onClicked: App.openLegacy("update")
            }
        }

        SettingsToggleRow {
            label: qsTr("Check for updates by itself")
            description: qsTr("Looks for a new version once a day while Portal is open. Nothing is installed without asking you.")
            keywords: "automatic update"
            present: Settings.has.updateAuto === true
            store: Settings
            settingKey: "checkUpdatesOnStart"
        }
    }

    SettingsGroup {
        title: qsTr("Opening and playing")

        SettingsChoiceRow {
            label: qsTr("Double-clicking an instance")
            description: qsTr("Play starts the game straight away. Open shows the instance page first.")
            keywords: "double click launch"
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
            keywords: "quit exit launch"
            store: Settings
            settingKey: "closeWhenGameStarts"
            switchName: "closeOnLaunchSwitch"
        }
    }

    SettingsGroup {
        id: folders

        title: qsTr("Where instances live")
        caption: qsTr("An instance is a folder with one copy of Minecraft in it. Portal can keep them in more than one place.")

        Repeater {
            model: Settings.instanceFolders

            SettingRow {
                id: folderRow

                required property var modelData
                required property int index

                readonly property real freeShare: modelData.totalBytes > 0 ? modelData.freeBytes / modelData.totalBytes : 1
                readonly property bool nearlyFull: freeShare < 0.1

                label: modelData.path
                labelWrap: false
                description: (modelData.instanceCount === 0 ? qsTr("No instances yet") : Format.count(modelData.instanceCount, qsTr("1 instance"), qsTr("%1 instances")) + (modelData.bytes > 0 ? ", " + SettingsText.bytes(modelData.bytes) : ""))
                             + (modelData.primary ? ". " + qsTr("New instances go here.") : "")
                keywords: "folder path drive disk location " + modelData.drive
                textMinimum: 280

                badges: SettingsTag {
                    visible: folderRow.modelData.primary && Settings.instanceFolders.length > 1
                    text: qsTr("Default")
                    tone: Theme.accentText
                    filled: true
                }

                notes: Row {
                    spacing: 10

                    SettingsMeter {
                        width: 96
                        anchors.verticalCenter: parent.verticalCenter
                        value: 1 - folderRow.freeShare
                        tone: folderRow.nearlyFull ? Theme.warning : Theme.textDim
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: folderRow.nearlyFull ? qsTr("Drive %1 is almost full: %2 free of %3").arg(folderRow.modelData.drive).arg(SettingsText.bytes(folderRow.modelData.freeBytes)).arg(SettingsText.bytes(folderRow.modelData.totalBytes))
                                                   : qsTr("Drive %1 has %2 free of %3").arg(folderRow.modelData.drive).arg(SettingsText.bytes(folderRow.modelData.freeBytes)).arg(SettingsText.bytes(folderRow.modelData.totalBytes))
                        role: "small"
                        color: folderRow.nearlyFull ? Theme.warning : Theme.textDim
                    }
                }

                Button {
                    visible: !folderRow.modelData.primary
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("Make default")
                    tip: qsTr("Put new instances in this folder")
                    onClicked: Settings.setPrimaryFolder(folderRow.modelData.path)
                }
                IconButton {
                    objectName: "removeFolder" + folderRow.index
                    visible: Settings.instanceFolders.length > 1
                    enabled: !folderRow.modelData.primary
                    extent: 28
                    iconName: "trash-2"
                    iconSize: 14
                    tip: folderRow.modelData.primary ? qsTr("Pick another default folder before removing this one") : qsTr("Remove from Portal. The files stay on disk.")
                    onClicked: {
                        const folder = folderRow.modelData
                        const at = folderRow.index
                        Settings.removeInstanceFolder(folder.path)
                        SettingsUi.offerUndo(folder.instanceCount > 0 ? qsTr("Folder removed. %1 left the library, their files are still on disk.").arg(Format.count(folder.instanceCount, qsTr("1 instance"), qsTr("%1 instances")))
                                                                      : qsTr("Folder removed. Nothing was deleted."),
                                             () => Settings.restoreInstanceFolder(folder, at))
                    }
                }
            }
        }

        SettingRow {
            label: qsTr("Add a folder")
            description: qsTr("Useful for a second drive. Instances already inside the folder you pick show up in your library.")
            keywords: "folder path drive location new add"

            Button {
                objectName: "addFolderButton"
                iconName: "folder-plus"
                text: qsTr("Add folder")
                onClicked: Settings.addInstanceFolder()
            }
        }
    }
}

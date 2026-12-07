import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("General")
    intro: qsTr("How Portal itself behaves: its language, its updates, and where it keeps your instances.")

    readonly property var more: SettingsUi.more
    readonly property bool proxyByHand: more !== null && (pane.more.proxyType === "socks5" || pane.more.proxyType === "http")

    function languageName(code) {
        const hit = Settings.languages.find(l => l.code === code)
        return hit ? hit.name : code
    }

    // The version, where instances live and the language, before any row.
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
            label: qsTr("Instances")
            value: String(Library.count)
            detailIsPath: Settings.instanceFolders.length === 1
            detail: Settings.instanceFolders.length > 1 ? qsTr("in %1 folders").arg(Settings.instanceFolders.length)
                  : Settings.instanceFolders.length === 1 ? Settings.instanceFolders[0].path : ""
        }
        SettingsFact {
            label: qsTr("Language")
            display: false
            value: pane.languageName(Settings.language)
            detail: Settings.languages.length > 1 ? qsTr("%1 to pick from").arg(Settings.languages.length) : ""
        }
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

        SettingsToggleRow {
            label: qsTr("Close Portal when the game ends")
            description: qsTr("Portal quits by itself once you leave Minecraft, so nothing is left running in the background.")
            keywords: "quit exit stop game closed after"
            store: pane.more
            settingKey: "quitWhenGameEnds"
        }

        SettingsToggleRow {
            label: qsTr("Keep track of play time")
            description: qsTr("Portal counts the hours you play each instance and shows them on its page. Off, the counters stop where they are.")
            keywords: "playtime hours time played record statistics"
            store: pane.more
            settingKey: "recordPlayTime"
        }
    }

    SettingsGroup {
        title: qsTr("Mods and modpacks")

        SettingsToggleRow {
            label: qsTr("Look for modpack updates")
            description: qsTr("Check Modrinth and CurseForge for newer modpack versions. Open an instance and choose Pack versions to see available versions and updates.")
            keywords: "modpack pack update check new version modrinth curseforge"
            store: pane.more
            settingKey: "checkPackUpdates"
        }

        SettingsToggleRow {
            label: qsTr("Offer to update a pack I already have")
            description: qsTr("When you install a modpack that is already in your library, Portal offers to update that instance instead of making a second one.")
            keywords: "modpack pack update existing instance duplicate prompt ask"
            store: pane.more
            settingKey: "askPackUpdates"
        }

        SettingsChoiceRow {
            label: qsTr("Mod updates to offer")
            description: pane.more === null ? "" : pane.more.modUpdateTypes === "release" ? qsTr("Only finished releases of a mod count as an update.")
                       : pane.more.modUpdateTypes === "beta" ? qsTr("Beta versions count as updates too. They arrive sooner and can be rougher.")
                       : qsTr("Every version a mod author publishes counts, alpha builds included.")
            keywords: "mod update release beta alpha channel versions"
            store: pane.more
            settingKey: "modUpdateTypes"
            choiceName: "modUpdateTypes"
            options: [
                { value: "release", label: qsTr("Releases") },
                { value: "beta", label: qsTr("And betas") },
                { value: "all", label: qsTr("Everything") }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Look for mod updates when Portal starts")
            description: qsTr("A short while after Portal opens it asks Modrinth and CurseForge about every instance's mods, a few requests each, and the counts show on the library, the bell and each instance.")
            keywords: "mod update check startup start automatic look"
            store: pane.more
            settingKey: "modUpdatesOnStart"
        }

        SettingsChoiceRow {
            label: qsTr("Look for mod updates again")
            description: pane.more === null ? "" : pane.more.modUpdatesEvery === "never" ? qsTr("Only when Portal starts or when you press Look now.")
                       : pane.more.modUpdatesEvery === "hourly" ? qsTr("Every hour while Portal is open. What was found is kept, so a site is only asked again when something changed or an hour has passed.")
                       : pane.more.modUpdatesEvery === "daily" ? qsTr("Once a day while Portal is open.")
                       : qsTr("Every six hours while Portal is open.")
            keywords: "mod update check interval hours often schedule automatic"
            store: pane.more
            settingKey: "modUpdatesEvery"
            choiceName: "modUpdatesEvery"
            options: [
                { value: "never", label: qsTr("Never") },
                { value: "hourly", label: qsTr("Hourly") },
                { value: "often", label: qsTr("Every 6 hours") },
                { value: "daily", label: qsTr("Daily") }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Install what a mod needs")
            description: qsTr("When a mod depends on other mods or libraries, Portal finds them, installs them and keeps them updated along with it.")
            keywords: "dependencies dependency required library automatic"
            store: pane.more
            settingKey: "modDependencies"
        }

        SettingsToggleRow {
            label: qsTr("Remember where mods came from")
            description: qsTr("Portal keeps a small note beside each mod saying which site and version it is. Updates, version changes and health checks all read it.")
            keywords: "metadata index packwiz toml mod tracking"
            store: pane.more
            settingKey: "modMetadata"

            notes: SettingsNote {
                visible: pane.more !== null && pane.more.modMetadata === false
                tone: "warning"
                text: qsTr("Without the notes, Portal cannot offer updates for mods or say which version one is.")
            }
        }

        SettingsToggleRow {
            label: qsTr("Find blocked CurseForge mods on Modrinth")
            description: qsTr("Some authors do not let launchers download their mods from CurseForge. Portal looks for the same file on Modrinth before it asks you to fetch it by hand.")
            keywords: "blocked mods curseforge modrinth fallback third party download"
            store: pane.more
            settingKey: "blockedModsFallback"
        }

        SettingsToggleRow {
            label: qsTr("Download game files when an instance is made")
            description: qsTr("Off, a new instance appears at once and Minecraft's own files are fetched the first time you press Play.")
            keywords: "download game files create instance assets libraries first launch"
            store: pane.more
            settingKey: "fetchGameFilesOnCreate"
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

    SettingsGroup {
        title: qsTr("Other folders")
        caption: qsTr("Where Portal keeps the rest. A path that does not start with a drive letter is inside Portal's own data folder.")

        SettingsTextRow {
            label: qsTr("Icons")
            description: qsTr("Instance icons you add yourself are copied here.")
            keywords: "folder path icons directory"
            store: pane.more
            settingKey: "iconsDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

        SettingsTextRow {
            label: qsTr("Java")
            description: qsTr("The Java versions Portal downloads are unpacked here. A change counts from the next start.")
            keywords: "folder path java jre directory runtime"
            store: pane.more
            settingKey: "javaDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

        SettingsTextRow {
            label: qsTr("Skins")
            description: qsTr("The skins in your wardrobe. A change counts from the next start, and skins already saved stay in the old folder.")
            keywords: "folder path skins wardrobe directory"
            store: pane.more
            settingKey: "skinsDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

        SettingsTextRow {
            label: qsTr("Browser downloads")
            description: qsTr("Where your browser saves files. When a mod has to be downloaded by hand, Portal watches this folder and picks the file up.")
            keywords: "folder path downloads browser blocked mods curseforge watch"
            store: pane.more
            settingKey: "downloadsDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

        SettingsToggleRow {
            label: qsTr("Look in its subfolders too")
            description: qsTr("For browsers that sort downloads into folders of their own.")
            keywords: "downloads subfolders recursive blocked mods"
            store: pane.more
            settingKey: "downloadsRecursive"
        }

        SettingsToggleRow {
            label: qsTr("Move picked-up files instead of copying them")
            description: qsTr("The file leaves the downloads folder once it is in the instance.")
            keywords: "downloads move copy blocked mods"
            store: pane.more
            settingKey: "moveBlockedMods"
        }
    }

    SettingsGroup {
        title: qsTr("Network")

        SettingsNumberRow {
            label: qsTr("Downloads at once")
            description: qsTr("How many files are fetched side by side. Lower it when downloads fail or the connection is shaky.")
            keywords: "concurrent downloads parallel limit connection speed"
            store: pane.more
            settingKey: "concurrentDownloads"
            from: 1
            to: 32
            unit: qsTr("files")
        }

        SettingsNumberRow {
            label: qsTr("Jobs at once")
            description: qsTr("How many other jobs, such as checking and unpacking files, run side by side.")
            keywords: "concurrent tasks parallel limit threads"
            store: pane.more
            settingKey: "concurrentTasks"
            from: 1
            to: 32
            unit: qsTr("jobs")
        }

        SettingsNumberRow {
            label: qsTr("Retries for a failed download")
            description: qsTr("How often Portal asks again before it gives up on a file and says so.")
            keywords: "retry retries failed download attempts"
            store: pane.more
            settingKey: "downloadRetries"
            from: 0
            to: 10
            unit: qsTr("times")
        }

        SettingsNumberRow {
            label: qsTr("Wait for a server")
            description: qsTr("How long a site may stay silent before Portal stops waiting for it.")
            keywords: "timeout http request seconds slow connection"
            store: pane.more
            settingKey: "requestTimeout"
            from: 5
            to: 600
            unit: qsTr("seconds")
        }

        SettingsSelectRow {
            label: qsTr("Proxy")
            description: pane.more === null ? "" : pane.more.proxyType === "system" ? qsTr("Portal uses the proxy Windows is set up with, if there is one.")
                       : pane.more.proxyType === "none" ? qsTr("Portal talks to the internet directly, whatever Windows says.")
                       : qsTr("Everything Portal downloads goes through the server below. The game makes its own connections.")
            keywords: "proxy socks5 http network vpn connection"
            store: pane.more
            settingKey: "proxyType"
            selectName: "proxyType"
            selectWidth: 190
            options: [
                { value: "system", label: qsTr("The one Windows uses") },
                { value: "none", label: qsTr("None") },
                { value: "socks5", label: "SOCKS5" },
                { value: "http", label: "HTTP" }
            ]
        }

        SettingRow {
            id: proxyServerRow
            label: qsTr("Proxy server")
            description: pane.proxyByHand ? qsTr("Its address and port.") : qsTr("Only used with a SOCKS5 or HTTP proxy.")
            keywords: "proxy address host port server"
            store: pane.more
            settingKeys: ["proxyAddress", "proxyPort"]
            advanced: true
            defaultText: "127.0.0.1 : 8080"
            dim: !pane.proxyByHand

            TextField {
                objectName: "proxyAddress"
                width: 170
                font.family: Theme.fontMono
                font.pixelSize: 12
                text: pane.more ? pane.more.proxyAddress : ""
                placeholderText: "127.0.0.1"
                Accessible.name: qsTr("Proxy address")
                onEditingFinished: {
                    pane.more.proxyAddress = text
                    text = Qt.binding(() => pane.more ? pane.more.proxyAddress : "")
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: ":"
                color: Theme.textDim
            }
            TextField {
                width: 72
                horizontalAlignment: TextInput.AlignHCenter
                text: pane.more ? pane.more.proxyPort : ""
                validator: IntValidator { bottom: 1; top: 65535 }
                invalid: !acceptableInput
                Accessible.name: qsTr("Proxy port")
                onEditingFinished: {
                    if (acceptableInput)
                        pane.more.proxyPort = parseInt(text)
                    text = Qt.binding(() => pane.more ? pane.more.proxyPort : "")
                }
            }
        }

        SettingRow {
            label: qsTr("Proxy sign-in")
            description: qsTr("Leave both empty when the proxy asks for none. The password is kept in Portal's settings file as it is typed.")
            keywords: "proxy user username password login authentication"
            store: pane.more
            settingKeys: ["proxyUser", "proxyPassword"]
            advanced: true
            defaultText: qsTr("empty")
            dim: !pane.proxyByHand

            TextField {
                width: 130
                text: pane.more ? pane.more.proxyUser : ""
                placeholderText: qsTr("User name")
                Accessible.name: qsTr("Proxy user name")
                onEditingFinished: {
                    pane.more.proxyUser = text
                    text = Qt.binding(() => pane.more ? pane.more.proxyUser : "")
                }
            }
            TextField {
                width: 130
                text: pane.more ? pane.more.proxyPassword : ""
                placeholderText: qsTr("Password")
                echoMode: activeFocus ? TextInput.Normal : TextInput.Password
                Accessible.name: qsTr("Proxy password")
                onEditingFinished: {
                    pane.more.proxyPassword = text
                    text = Qt.binding(() => pane.more ? pane.more.proxyPassword : "")
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("External tools")

        SettingsTextRow {
            label: qsTr("Editor for component files")
            description: qsTr("The program that opens when you edit a customized component of an instance. Empty uses whatever Windows opens .json files with.")
            keywords: "json editor text external tool notepad code component"
            store: pane.more
            settingKey: "jsonEditor"
            browse: "program"
            mono: true
            fieldWidth: 330
            placeholder: qsTr("The Windows default")
        }
    }
}

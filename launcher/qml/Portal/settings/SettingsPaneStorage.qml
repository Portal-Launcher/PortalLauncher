import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    signal navigate(string page, var args)

    title: qsTr("Storage")
    intro: qsTr("What Portal keeps on your disk, and what you can get back.")

    readonly property var partNames: ({
        instances: { name: qsTr("Instances"), detail: qsTr("Your worlds, mods, resource packs and settings") },
        pool: { name: qsTr("Shared files"), detail: qsTr("Mods and packs that several instances use, and the game's own files, stored once") },
        caches: { name: qsTr("Caches"), detail: qsTr("Things Portal can download or rebuild again") },
        java: { name: qsTr("Java"), detail: qsTr("The Java versions Portal manages for you") },
        backups: { name: qsTr("Backups"), detail: qsTr("Copies of your worlds, kept inside each instance") },
        archives: { name: qsTr("Archived instances"), detail: qsTr("Instances packed into one file each, out of your library") }
    })
    // Nothing has been measured yet. Measuring reads the whole library, so it waits until
    // this section is really on screen: the page is built ahead of time, long before anyone looks.
    readonly property bool unmeasured: !Storage.scanning && Storage.scannedAt <= 0

    function measureIfSeen() {
        if (visible) {
            Storage.findRoom()
            OnlyHere.look()
        }
    }

    onVisibleChanged: measureIfSeen()
    // A turn later: the page decides whether a new section is near enough to be drawn right after it is built.
    Component.onCompleted: Qt.callLater(measureIfSeen)

    // One way to more room, by its place in the list. Written out three times below rather than made by a Repeater, so
    // a search finds them like every other row.
    component RoomWay: SettingRow {
        id: wayRow

        property int place: 0
        readonly property var way: Storage.roomWays[place] ?? null

        present: way !== null
        label: way ? way.title : ""
        searchName: qsTr("The quickest ways to more room")
        description: way ? way.detail : ""
        keywords: "free up disk space full drive quick more room archive backups caches"
        iconName: !way ? "" : way.key === "caches" ? "brush-cleaning" : way.key === "backups" ? "history" : "archive"

        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: !wayRow.way ? "" : wayRow.way.key === "archive" ? qsTr("At least %1").arg(SettingsText.bytes(wayRow.way.bytes)) : SettingsText.bytes(wayRow.way.bytes)
            tabular: true
            color: Theme.text
        }
        Button {
            objectName: "roomWay-" + (wayRow.way ? wayRow.way.key : "")
            size: "sm"
            text: wayRow.way ? wayRow.way.button : ""
            // Three rows with buttons of one word each: which one it is belongs to what is read out.
            Accessible.description: wayRow.label
            onClicked: {
                const way = wayRow.way
                if (way.key === "archive")
                    LibraryFlow.archiveMany(way.ids)
                else if (way.key === "backups")
                    backupsDialog.open()
                // Without a connection only the old logs may go.
                else if (getBack.cutOff)
                    Storage.clearCache("logs")
                else
                    Storage.clearAllCaches()
            }
        }
    }

    SettingsGroup {
        id: roomGroup

        readonly property bool drive: Storage.drive.freeBytes !== undefined

        title: qsTr("The quickest ways to more room")

        SettingRow {
            label: !roomGroup.drive ? qsTr("Looking at the drive") : !(Storage.drive.freeBytes > 0) ? qsTr("No room left on %1").arg(Storage.drive.drive) : qsTr("%1 free on %2").arg(SettingsText.bytes(Storage.drive.freeBytes)).arg(Storage.drive.drive)
            searchName: qsTr("Free space on the drive")
            description: Storage.roomWays.length > 0 ? qsTr("What comes back by itself stands first, then what gives the most.")
                       : Storage.findingRoom || pane.unmeasured ? qsTr("Working out what would give you the most room.")
                       : qsTr("Nothing Portal keeps here would give you much more.")
            keywords: "free disk space left full drive room"
            iconName: "hard-drive"

            notes: [
                SettingsNote {
                    visible: Storage.findingRoom && Storage.roomWays.length > 0
                    busy: true
                    text: qsTr("Still looking at instances you haven't played for a while.")
                },
                SettingsNote {
                    visible: Storage.binnedBytes >= 1e6
                    iconName: "trash-2"
                    text: Qt.platform.os === "windows" ? qsTr("%1 that you deleted or archived since Portal was opened is still in the recycle bin. It takes up room until you empty the bin.").arg(SettingsText.bytes(Storage.binnedBytes))
                                                       : qsTr("%1 that you deleted or archived since Portal was opened is still in the trash. It takes up room until you empty the trash.").arg(SettingsText.bytes(Storage.binnedBytes))
                }
            ]
        }
        RoomWay {
            place: 0
        }
        RoomWay {
            place: 1
        }
        RoomWay {
            place: 2
        }
    }

    LazyDialog {
        id: backupsDialog
        dialog: SettingsBackupsDialog {}
    }

    SettingsGroup {
        SettingRow {
            label: Storage.scanning || pane.unmeasured ? qsTr("Measuring") : qsTr("Portal uses %1").arg(SettingsText.bytes(Storage.totalBytes))
            searchName: qsTr("Disk space Portal uses")
            description: Storage.scanning || pane.unmeasured ? qsTr("Adding up every folder. Big libraries take a moment.") : qsTr("Measured %1.").arg(Format.agoInside(Storage.scannedAt))
            keywords: "disk space usage size storage drive gigabytes instances pool caches java backups"

            Button {
                objectName: "storageRescan"
                busy: Storage.scanning
                iconName: "rotate-cw"
                text: qsTr("Measure again")
                onClicked: Storage.rescan()
            }

            below: SettingsUsageBar {
                loading: Storage.scanning || pane.unmeasured
                parts: Storage.parts.map(p => ({ key: p.key, bytes: p.bytes, name: pane.partNames[p.key].name, detail: pane.partNames[p.key].detail }))
            }
        }
    }

    // The instance list dialog is built the first time it is asked for.
    Loader {
        id: instancesDialog

        readonly property bool opened: item !== null && item.opened

        function openOn(tab) {
            active = true
            item.openOn(tab)
        }

        active: false
        source: active ? "SettingsStorageDialog.qml" : ""
    }

    Connections {
        target: Storage
        // An archive that went to the recycle bin gets the same toast and Undo as the library gives;
        // for an instance the window itself already says so. The dialog says it in its own footer.
        function onMovedToRecycleBin(id, name, freed) {
            if (!instancesDialog.opened && Storage.isArchive(id))
                SettingsUi.recycleToast(id, name, freed)
        }
    }

    // The toast's Undo button comes back as a key; the shell only knows the library's.
    Connections {
        target: App
        function onToastActionTriggered(actionKey) {
            if (actionKey.startsWith("storage.undoMove:"))
                Storage.undoMove(actionKey.substring("storage.undoMove:".length))
        }
    }

    SettingsGroup {
        title: qsTr("Instances")
        caption: qsTr("Biggest first. Archive packs an instance into one file and takes it out of your library; Restore brings it back.")

        SettingRow {
            id: largestRow
            label: qsTr("Taking the most room")
            description: Storage.instances.length === 0 ? qsTr("No instances yet.")
                       : qsTr("%1 using %2 between them.").arg(qsTr("%Ln instances", "", Storage.instances.length)).arg(SettingsText.bytes(Storage.instancesBytes))
            keywords: "instances largest biggest size archive delete remove disk space pack compress"
            iconName: "boxes"

            Button {
                objectName: "storageSeeAll"
                enabled: Storage.instances.length > 0
                text: qsTr("See all %1").arg(Storage.instances.length)
                onClicked: instancesDialog.openOn("all")
            }

            below: Column {
                x: -(largestRow.textInset + 16)
                width: largestRow.width
                visible: Storage.instances.length > 0

                Repeater {
                    model: Storage.instances.slice(0, 5)

                    SettingsStorageRow {
                        id: topRow

                        required property var modelData
                        required property int index

                        // A row that is being taken away has no parent for a moment.
                        width: parent ? parent.width : 0
                        row: modelData
                        maxBytes: Storage.instances.length > 0 ? Storage.instances[0].bytes : 1
                        first: index === 0
                        progress: Storage.working[modelData.instanceId] ?? -1
                        onArchive: LibraryFlow.archive(modelData.instanceId)
                        onRecycle: Storage.moveToRecycleBin(modelData.instanceId)
                    }
                }
            }
        }

        SettingRow {
            label: qsTr("Not played in %1 months").arg(Storage.staleMonths)
            searchName: qsTr("Instances not played for months")
            description: Storage.staleInstances.length > 0
                         ? qsTr("%1 using %2. Archiving packs each into one smaller file.").arg(qsTr("%Ln instances", "", Storage.staleInstances.length)).arg(SettingsText.bytes(Storage.staleBytes))
                         : Storage.longestIdle ? qsTr("Nothing yet. The longest untouched is %1, idle for %2.").arg(Storage.longestIdle.name).arg(qsTr("%Ln days", "", Storage.longestIdle.idleDays))
                         : qsTr("Nothing yet.")
            keywords: "stale old unused idle not played months archive free space"
            iconName: "moon"

            Button {
                objectName: "storageReviewStale"
                enabled: Storage.staleInstances.length > 0
                text: qsTr("Review")
                onClicked: instancesDialog.openOn("stale")
            }
        }

        SettingRow {
            present: Storage.archives.length > 0
            label: qsTr("Archived instances")
            description: qsTr("%1 packed into %2. Restore one and it returns to your library as it was.").arg(qsTr("%Ln instances", "", Storage.archives.length)).arg(SettingsText.bytes(Storage.archivesBytes))
            keywords: "archive archived restore packed zip"
            iconName: "archive"

            Button {
                objectName: "storageOpenArchives"
                text: qsTr("Open")
                onClicked: instancesDialog.openOn("archived")
            }
        }
    }

    SettingsGroup {
        id: shareGroup

        readonly property var sharing: Storage.sharing
        readonly property var check: Storage.fileCheck
        readonly property bool known: sharing.known === true
        readonly property bool busy: Storage.storeState === "sharing" || Storage.storeState === "checking"

        function why(code) {
            switch (code) {
            case "cloud": return qsTr("That folder is kept in step with the internet, and each shared name would upload as a file of its own")
            case "drive": return qsTr("it is on another drive, with nowhere beside it to keep shared files")
            case "unsupported": return qsTr("that drive cannot give a file two names (FAT, exFAT and network drives cannot)")
            case "readonly": return qsTr("some of its files, or the drive, are read-only")
            case "full": return qsTr("the drive is full")
            case "unguarded": return qsTr("on that drive a change made in one instance could reach the others")
            }
            return qsTr("the files could not be shared there")
        }

        title: qsTr("One copy of each mod")
        caption: qsTr("Every mod, resource pack and shader pack is kept once on disk, however many instances use it. Each instance's folders still hold every file by name, and a change in one instance never reaches another.")

        SettingRow {
            id: sharedRow
            label: !shareGroup.known ? (Storage.storeState === "sharing" ? qsTr("Sharing the files of your instances") : qsTr("Shared mods"))
                 : qsTr("%1 stored once").arg(qsTr("%Ln files", "", shareGroup.sharing.sharedFiles))
            description: !shareGroup.known ? qsTr("Portal looks over your library a little after it starts, and again whenever files arrive in an instance.")
                       : shareGroup.sharing.sharedFiles > 0
                         ? qsTr("Each is used by more than one instance and is on disk once. %1 of shared files in all.").arg(SettingsText.bytes(shareGroup.sharing.sharedBytes))
                         : qsTr("No two instances use the same file yet. When they do, it is stored once.")
            keywords: "shared store mods once duplicate dedupe reclaim free space copies hard link instances"
            iconName: "copy-minus"

            Label {
                visible: shareGroup.known && shareGroup.sharing.savedBytes > 0
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("%1 saved").arg(SettingsText.bytes(shareGroup.sharing.savedBytes))
                tabular: true
                color: Theme.text
            }
            Button {
                objectName: "storeShareNow"
                size: "sm"
                enabled: !shareGroup.busy
                iconName: "rotate-cw"
                text: qsTr("Look again")
                tip: qsTr("Go over every instance now instead of waiting for files to arrive")
                onClicked: Storage.shareNow()
            }

            notes: [
                SettingsNote {
                    visible: Storage.storeState === "sharing"
                    iconName: "refresh-cw"
                    text: qsTr("Going over the instances. A file is only replaced by a shared one after its bytes are compared, and nothing is touched while its game runs.")
                },
                ProgressBar {
                    visible: Storage.storeState === "sharing"
                    width: parent.width
                    value: Storage.storeProgress
                },
                SettingsNote {
                    visible: shareGroup.known && (shareGroup.sharing.linked ?? 0) > 0
                    tone: "good"
                    text: qsTr("The last look found %1 stored twice and shared them, freeing %2.").arg(qsTr("%Ln files", "", shareGroup.sharing.linked ?? 0)).arg(SettingsText.bytes(shareGroup.sharing.freed ?? 0))
                },
                SettingsNote {
                    visible: shareGroup.known && shareGroup.sharing.paused === true
                    iconName: "pause"
                    text: qsTr("Paused while a game runs, so the game has the disk to itself. It carries on when the game closes.")
                },
                SettingsNote {
                    visible: shareGroup.known && shareGroup.sharing.paused !== true && shareGroup.sharing.waitingOnGames > 0
                    iconName: "gamepad-2"
                    text: qsTr("%1 running. Its files are shared when the game closes.").arg(qsTr("%Ln instances have their games", "", shareGroup.sharing.waitingOnGames ?? 0))
                },
                Repeater {
                    model: shareGroup.known ? shareGroup.sharing.apart : []

                    SettingsNote {
                        required property var modelData
                        tone: "warning"
                        text: qsTr("Instances in %1 keep their own copies: %2.").arg(modelData.folder).arg(shareGroup.why(modelData.why))
                    }
                }
            ]
        }

        SettingRow {
            present: shareGroup.known && shareGroup.sharing.heldBytes > 0
            label: qsTr("Kept so they can come back")
            description: {
                const held = shareGroup.sharing
                if (held.heldByBackups > 0 && held.heldElsewhere > 0)
                    return (Qt.platform.os === "windows" ? qsTr("Mods no instance uses any more, kept because an undo (%1) or the recycle bin (%2) can still bring them back. They go when those do.") : qsTr("Mods no instance uses any more, kept because an undo (%1) or the trash (%2) can still bring them back. They go when those do.")).arg(SettingsText.bytes(held.heldByBackups)).arg(SettingsText.bytes(held.heldElsewhere))
                if (held.heldByBackups > 0)
                    return qsTr("Mods no instance uses any more, kept because an undo can still put them back: the last working set of an instance, or what it had before a mod update. They go when those do.")
                return (Qt.platform.os === "windows" ? qsTr("Mods no instance uses any more, kept because something can still bring them back: an instance or mod in the recycle bin, or a copy outside Portal. They go once nothing does.") : qsTr("Mods no instance uses any more, kept because something can still bring them back: an instance or mod in the trash, or a copy outside Portal. They go once nothing does."))
            }
            keywords: "kept undo recycle bin trash backup good set held shared"
            iconName: "undo-2"

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: SettingsText.bytes(shareGroup.sharing.heldBytes ?? 0)
                tabular: true
                color: Theme.text
            }
        }

        SettingRow {
            present: shareGroup.known && shareGroup.sharing.unusedBytes > 0
            label: qsTr("Not used by anything")
            description: qsTr("Stored files nothing has a name for any more. Portal lets them go on its next look, a few seconds from now.")
            keywords: "unused orphan leftover shared store"
            iconName: "trash"

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: SettingsText.bytes(shareGroup.sharing.unusedBytes ?? 0)
                tabular: true
                color: Theme.text
            }
        }

        SettingRow {
            present: Storage.keptCount > 0
            label: qsTr("Kept files")
            description: qsTr("Mods that were changed or damaged when Portal put the original back, as they were, in case they are yours. Portal never removes them.")
            keywords: "kept files changed damaged replaced mod original mine recover"
            iconName: "copy"

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("%1, %2").arg(qsTr("%Ln files", "", Storage.keptCount)).arg(SettingsText.bytes(Storage.keptBytes))
                tabular: true
                color: Theme.text
            }
            Button {
                objectName: "storageKept"
                size: "sm"
                text: qsTr("Open folder")
                onClicked: Storage.showKept()
            }
        }

        SettingRow {
            id: checkRow
            label: qsTr("Check stored files")
            description: qsTr("Reads every stored file and compares it with the hash it was downloaded with. A damaged file would be damaged in every instance that shares it, so Portal fetches it again.")
            keywords: "verify check repair damaged corrupt integrity hash files"
            iconName: "shield-check"

            Button {
                objectName: "storeCheck"
                enabled: !shareGroup.busy
                busy: Storage.storeState === "checking"
                text: Storage.storeState === "checking" ? qsTr("Checking") : qsTr("Check files")
                onClicked: Storage.checkFiles()
            }

            notes: [
                ProgressBar {
                    visible: Storage.storeState === "checking"
                    width: parent.width
                    value: Storage.storeProgress
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && shareGroup.check.damaged === 0
                    tone: "good"
                    text: qsTr("Checked %1 (%2). Every one is as it was downloaded.").arg(qsTr("%Ln files", "", shareGroup.check.entries ?? 0)).arg(SettingsText.bytes(shareGroup.check.bytes ?? 0))
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && shareGroup.check.repaired > 0
                    tone: "good"
                    text: qsTr("%Ln files had gone bad and were fetched again. Every instance that uses them has the good copy now.", "", shareGroup.check.repaired ?? 0)
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && (shareGroup.check.spoilt ?? 0) > 0
                    text: qsTr("What was replaced is kept as it was, in case it was yours.")
                    actionText: qsTr("Show it")
                    actionIcon: "folder-open"
                    onTriggered: Storage.showKept()
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && (shareGroup.check.busy ?? 0) > 0
                    text: qsTr("%Ln files were written to just now, so nothing was done there. Check again once that is over.", "", shareGroup.check.busy ?? 0)
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && (shareGroup.check.released ?? []).length > 0
                    text: qsTr("Changed by hand, and now that instance's own copy: %1.").arg((shareGroup.check.released ?? []).join(", "))
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && (shareGroup.check.kept ?? []).length > 0
                    text: qsTr("Changed by hand while several instances shared it: %1. They have the original again, and the changed one is kept.").arg((shareGroup.check.kept ?? []).join(", "))
                    actionText: qsTr("Show it")
                    actionIcon: "folder-open"
                    onTriggered: Storage.showKept()
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && (shareGroup.check.lost ?? []).length > 0
                    tone: "danger"
                    text: qsTr("Damaged and not found online: %1. Reinstall them from the Content tab of the instances that use them.").arg((shareGroup.check.lost ?? []).join(", "))
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && (shareGroup.check.waiting ?? []).length > 0
                    tone: "warning"
                    iconName: "wifi-off"
                    text: qsTr("Damaged, and there is no connection to fetch a good copy: %1. Portal does it as soon as there is one.").arg((shareGroup.check.waiting ?? []).join(", "))
                }
            ]
        }
    }

    // One cache Portal can empty: how much it holds, and Clear. Written out once per cache below
    // rather than made by a Repeater, so each is found by name in a search.
    component SettingsCacheRow: SettingRow {
        id: cacheRow

        property string cacheKey
        readonly property real bytes: (Storage.caches.find(c => c.key === cacheKey) || { bytes: 0 }).bytes

        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: SettingsText.bytes(cacheRow.bytes)
            tabular: true
            color: cacheRow.bytes > 0 ? Theme.text : Theme.textDim
        }
        Button {
            objectName: "clearCache-" + cacheRow.cacheKey
            size: "sm"
            // Old logs can go at any time.
            enabled: cacheRow.bytes > 0 && (cacheRow.cacheKey === "logs" || !getBack.cutOff)
            text: qsTr("Clear")
            onClicked: Storage.clearCache(cacheRow.cacheKey)
        }
    }

    SettingsGroup {
        id: tidyGroup

        readonly property var tidy: Storage.housekeeping
        readonly property var last: (tidy.history ?? [])[0] ?? null
        readonly property var soon: tidy.next ?? []

        // "Minecraft 1.18.2, Java 16 and 3 more"
        function named(names, most) {
            const all = names.filter((n, i) => names.indexOf(n) === i)
            if (all.length > most)
                return qsTr("%1 and %2 more").arg(all.slice(0, most - 1).join(", ")).arg(all.length - most + 1)
            return all.length > 1 ? qsTr("%1 and %2").arg(all.slice(0, -1).join(", ")).arg(all[all.length - 1]) : all.join("")
        }
        function what(entry) {
            const names = entry.names ?? []
            const parts = names.length > 0 ? [named(names, 4)] : []
            if (entry.bytes - entry.downloads > 0 && names.length === 0)
                parts.push(qsTr("libraries no instance used any more"))
            if (entry.downloads > 0)
                parts.push(qsTr("old downloads"))
            return parts.length > 1 ? qsTr("%1 and %2").arg(parts[0]).arg(parts[1]) : parts.join("")
        }

        title: qsTr("Housekeeping")

        SettingsToggleRow {
            label: qsTr("Keep Portal tidy by itself")
            description: qsTr("Old downloads go, and so do Minecraft versions, their sounds and Java that none of your instances has needed for two weeks. They download again if something needs them. Worlds, screenshots, settings, backups and files you added are never touched.")
            keywords: "automatic housekeeping clean cleanup tidy unused old versions java libraries assets cache free space"
            checked: tidyGroup.tidy.on === true
            switchName: "housekeepingSwitch"
            onFlipped: on => Storage.setHousekeeping(on)
        }
        SettingRow {
            present: tidyGroup.tidy.on === true || tidyGroup.last !== null
            label: tidyGroup.last !== null ? qsTr("Last cleaned %1").arg(Format.agoInside(tidyGroup.last.at)) : qsTr("Nothing to clean so far")
            searchName: qsTr("What housekeeping cleaned")
            description: tidyGroup.last !== null ? tidyGroup.what(tidyGroup.last)
                       : tidyGroup.tidy.lookedAt > 0 ? qsTr("Portal looked %1 and left everything where it is.").arg(Format.agoInside(tidyGroup.tidy.lookedAt))
                       : qsTr("Portal looks a few minutes after it starts, never while a game runs or something downloads.")
            keywords: "history cleaned freed log when"
            iconName: "brush-cleaning"

            Label {
                visible: tidyGroup.last !== null
                anchors.verticalCenter: parent.verticalCenter
                text: tidyGroup.last !== null ? qsTr("%1 freed").arg(SettingsText.bytes(tidyGroup.last.bytes)) : ""
                tabular: true
                color: Theme.text
            }

            notes: [
                SettingsNote {
                    visible: tidyGroup.tidy.on === true && tidyGroup.tidy.offline === true
                    iconName: "wifi-off"
                    text: qsTr("Nothing goes while there is no connection, because nothing could come back.")
                },
                SettingsNote {
                    visible: tidyGroup.tidy.on === true && String(tidyGroup.tidy.why ?? "").length > 0
                    iconName: "pause"
                    text: qsTr("Game files are left alone for now. %1").arg(tidyGroup.tidy.why ?? "")
                },
                SettingsNote {
                    visible: tidyGroup.tidy.on === true && String(tidyGroup.tidy.why ?? "").length === 0 && tidyGroup.soon.length > 0
                    iconName: "clock"
                    text: tidyGroup.soon.length > 0
                          ? qsTr("Next: %1, after %Ln more days without anything needing them.", "", tidyGroup.soon[0].days).arg(tidyGroup.named(tidyGroup.soon.map(n => n.name), 4))
                          : ""
                },
                SettingsNote {
                    visible: (tidyGroup.tidy.away ?? []).length > 0
                    iconName: "hard-drive"
                    text: (tidyGroup.tidy.away ?? []).length > 0
                          ? (tidyGroup.tidy.away.length === 1 ? qsTr("%1 is not here right now, perhaps on a drive that is not plugged in. What was needed there is kept.").arg(tidyGroup.tidy.away[0])
                                                                 : qsTr("%Ln instances are not here right now, perhaps on a drive that is not plugged in. What was needed there is kept.", "", tidyGroup.tidy.away.length))
                          : ""
                },
                Repeater {
                    model: (tidyGroup.tidy.history ?? []).slice(1, 5)

                    SettingsNote {
                        required property var modelData
                        iconName: "history"
                        text: qsTr("%1: %2, %3 freed").arg(Format.ago(modelData.at)).arg(tidyGroup.what(modelData)).arg(SettingsText.bytes(modelData.bytes))
                    }
                }
            ]
        }
    }

    SettingsGroup {
        id: getBack

        // What cannot be fetched again now is not thrown away now.
        readonly property bool cutOff: Connection.offline || Connection.troubled

        title: qsTr("Get space back")

        SettingsCacheRow {
            cacheKey: "downloads"
            label: qsTr("Downloaded packs and pictures")
            keywords: "cache clear delete free space temporary downloads modpack files icons"
            description: qsTr("Modpack files Portal fetched to install them, what you saw while browsing, and the maps drawn of your worlds. All of it comes back when it is needed; a big world's map takes a few minutes.")
        }
        SettingsCacheRow {
            cacheKey: "metadata"
            label: qsTr("Version lists")
            keywords: "cache clear delete free space temporary metadata versions meta"
            description: qsTr("What Portal knows about Minecraft and mod loader versions. Fetched again the next time they are needed, so the next start of a game has to be online.")
        }
        SettingsCacheRow {
            cacheKey: "logs"
            label: qsTr("Old logs and crash reports")
            keywords: "cache clear delete free space temporary logs crash reports"
            description: qsTr("Portal's logs, game logs and crash reports older than 30 days. Recent ones are kept.")
        }

        SettingRow {
            label: qsTr("Clear every cache")
            description: getBack.cutOff ? qsTr("There is no connection right now, and most of this could not be fetched again.")
                                        : qsTr("Does all of the above in one go. Portal fetches what it needs again, so the next start of a game has to be online.")
            keywords: "cache clear all delete free space"

            Button {
                objectName: "clearAllCaches"
                enabled: Storage.cachesBytes > 0 && !getBack.cutOff
                iconName: "brush-cleaning"
                text: Storage.cachesBytes > 0 ? qsTr("Clear %1").arg(SettingsText.bytes(Storage.cachesBytes)) : qsTr("All clear")
                onClicked: Storage.clearAllCaches()
            }
        }
    }

    SettingsGroup {
        title: qsTr("Backups")

        SettingRow {
            label: qsTr("World backups")
            description: qsTr("Portal can zip your worlds before each start of the game, and keeps the newest few of each. Every instance sets that on its own page, under Settings.")
            keywords: "backup retention keep delete old history worlds"
            iconName: "archive"

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: SettingsText.bytes(Storage.backupsBytes)
                tabular: true
                color: Storage.backupsBytes > 0 ? Theme.text : Theme.textDim
            }
            Button {
                objectName: "storageBackups"
                size: "sm"
                enabled: Storage.backupCount > 0
                text: qsTr("Look through")
                onClicked: backupsDialog.open()
            }

            notes: SettingsNote {
                iconName: "archive"
                text: Storage.scanning || pane.unmeasured ? qsTr("Counting the backups.")
                    : Storage.backupCount > 0 ? qsTr("%1 on disk right now, using %2.").arg(qsTr("%Ln backups", "", Storage.backupCount)).arg(SettingsText.bytes(Storage.backupsBytes))
                    : qsTr("No backups on disk right now.")
            }
        }

        SettingRow {
            id: onlyHere

            property bool everything: false
            readonly property int count: OnlyHere.worlds.length
            readonly property bool known: OnlyHere.state === "known" || count > 0

            objectName: "onlyHereRow"
            iconName: count > 0 || !known ? "monitor" : "check"
            label: !known ? qsTr("Looking for worlds that are only on this PC") : count === 0 ? qsTr("No world is only on this PC") : qsTr("%n world(s) are only on this PC", "", count)
            searchName: qsTr("What is only on this PC")
            answers: qsTr("what happens if my pc breaks; are my worlds backed up; save my worlds; back up to a usb drive")
            description: count === 0 && known ? qsTr("Every world is with a friend, in your Google Drive, or was saved to another drive after you last played it.")
                : qsTr("If this PC breaks, they are gone. The backups above are on the same drive, and your account has the list of your instances, not your worlds.") + " "
                  + (Together.available ? qsTr("There are two ways out, both in a world's menu: Keep it going together puts it in your Google Drive, also when you play it alone, and Save as a .zip can go on another drive.")
                                        : qsTr("Save as a .zip, in a world's menu, can put a copy on another drive."))
            keywords: "worlds only here lost broken pc backup usb drive google drive copy safe"

            notes: SettingsNote {
                visible: OnlyHere.files.length > 0
                iconName: "file"
                text: OnlyHere.files.length > 5 ? qsTr("Files of yours that come from no site are only here too: %1, and %n more.", "", OnlyHere.files.length - 5).arg(OnlyHere.files.slice(0, 5).join(", "))
                                                : qsTr("Files of yours that come from no site are only here too: %1.").arg(OnlyHere.files.join(", "))
            }

            below: Column {
                visible: onlyHere.count > 0
                width: parent ? parent.width : 0
                spacing: 2

                Repeater {
                    model: onlyHere.everything ? OnlyHere.worlds : OnlyHere.worlds.slice(0, 5)

                    Item {
                        id: lone
                        required property var modelData
                        width: parent.width
                        height: Math.max(48, loneWords.height + 12)

                        Column {
                            id: loneWords
                            anchors.left: parent.left
                            anchors.right: loneOpen.left
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2

                            Label {
                                width: parent.width
                                text: lone.modelData.name
                                role: "strong"
                            }
                            Label {
                                width: parent.width
                                role: "small"
                                color: Theme.textMuted
                                text: lone.modelData.copied > 0 ? qsTr("In %1, played since it was saved to another drive %2").arg(lone.modelData.instance).arg(Format.agoInside(lone.modelData.copied))
                                                                : qsTr("In %1, played %2").arg(lone.modelData.instance).arg(Format.agoInside(lone.modelData.played))
                            }
                        }
                        Button {
                            id: loneOpen
                            objectName: "onlyHereOpen"
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            text: qsTr("Open")
                            Accessible.name: qsTr("Open %1 in %2").arg(lone.modelData.name).arg(lone.modelData.instance)
                            onClicked: pane.navigate("instance", { id: lone.modelData.instanceId, tab: "worlds" })
                        }
                    }
                }
                Button {
                    visible: onlyHere.count > 5
                    variant: "ghost"
                    size: "sm"
                    text: onlyHere.everything ? qsTr("Show fewer") : qsTr("Show all %1").arg(onlyHere.count)
                    onClicked: onlyHere.everything = !onlyHere.everything
                }
            }
        }
    }
}

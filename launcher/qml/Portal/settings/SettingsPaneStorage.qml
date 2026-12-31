import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    signal navigate(string page, var args)

    title: qsTr("Storage")
    intro: qsTr("What Portal stores on your disk, and how to free up space.")

    readonly property var partNames: ({
        instances: { name: qsTr("Instances"), detail: qsTr("Your worlds, mods, resource packs and settings") },
        pool: { name: qsTr("Shared files"), detail: qsTr("Mods and packs that several instances use, and the game's own files, stored once") },
        caches: { name: qsTr("Caches"), detail: qsTr("Things Portal can download or rebuild again") },
        java: { name: qsTr("Java"), detail: qsTr("The Java versions Portal manages for you") },
        backups: { name: qsTr("Backups"), detail: qsTr("Copies of your worlds, and what was put aside before a repair or an update") },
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

    // Only what the bin can give back is offered back.
    function sayBinned(text, token) {
        if (token > 0)
            SettingsUi.offerUndo(text, () => Storage.undoBinned(token))
        else
            App.toast("success", text, "")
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
        // Without the name: the row that was pressed has just changed, and a long one would leave no room for the rest.
        function onBackupsTrimmed(name, count, bytes, token) {
            pane.sayBinned((Qt.platform.os === "windows" ? qsTr("%1 moved to the recycle bin (%2)") : qsTr("%1 moved to the trash (%2)")).arg(qsTr("%Ln old backups", "", count)).arg(SettingsText.bytes(bytes)), token)
        }
        function onHalfInstanceBinned(name, bytes, token) {
            pane.sayBinned(Qt.platform.os === "windows" ? qsTr("Folder moved to the recycle bin (%1)").arg(SettingsText.bytes(bytes)) : qsTr("Folder moved to the trash (%1)").arg(SettingsText.bytes(bytes)), token)
        }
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
                         : Storage.longestIdle ? qsTr("None yet. The longest unplayed is %1, for %2.").arg(Storage.longestIdle.name).arg(qsTr("%Ln days", "", Storage.longestIdle.idleDays))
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
            id: halfRow
            objectName: "halfInstancesRow"
            present: Storage.halfInstances.length > 0
            label: qsTr("Imports that never finished")
            description: qsTr("%1 using %2. Portal can't open them, so they aren't in your library.").arg(qsTr("%Ln folders", "", Storage.halfInstances.length)).arg(SettingsText.bytes(Storage.halfInstancesBytes))
            keywords: "broken failed import unfinished leftover folder instance missing hidden remove delete free space"
            iconName: "package-open"

            below: Column {
                x: -(halfRow.textInset + 16)
                width: halfRow.width

                Repeater {
                    model: Storage.halfInstances

                    SettingsSpaceRow {
                        required property var modelData
                        required property int index

                        width: parent ? parent.width : 0
                        first: index === 0
                        name: modelData.name
                        // Worlds are the one thing in there nobody can download again.
                        meta: modelData.worlds > 0 ? qsTr("%Ln worlds inside", "", modelData.worlds) : qsTr("No worlds inside")
                        warn: modelData.worlds > 0
                        bytes: modelData.bytes
                        busy: Storage.working[modelData.path] !== undefined
                        actionName: "halfInstanceBin"
                        actionIcon: "trash-2"
                        actionText: qsTr("Remove")
                        actionTip: Qt.platform.os === "windows" ? qsTr("Move this folder to the recycle bin") : qsTr("Move this folder to the trash")
                        onActed: Storage.binHalfInstance(modelData.path)
                    }
                }
            }
        }

        SettingRow {
            present: Storage.archives.length > 0
            label: qsTr("Archived instances")
            description: qsTr("%1 packed into %2. Restore one to put it back in your library.").arg(qsTr("%Ln instances", "", Storage.archives.length)).arg(SettingsText.bytes(Storage.archivesBytes))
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
            case "cloud": return qsTr("that folder syncs online, and every shared file would be uploaded separately for each instance")
            case "drive": return qsTr("it's on another drive with no place for shared files")
            case "unsupported": return qsTr("that drive doesn't support shared files (FAT, exFAT and network drives don't)")
            case "readonly": return qsTr("some of its files, or the drive, are read-only")
            case "full": return qsTr("the drive is full")
            case "unguarded": return qsTr("on that drive a change made in one instance could reach the others")
            }
            return qsTr("the files could not be shared there")
        }

        title: qsTr("One copy of each mod")
        caption: qsTr("Every mod, resource pack and shader pack is stored once on disk, however many instances, or server folders inside them, use it. A change in one instance never affects another.")

        SettingRow {
            id: sharedRow
            label: !shareGroup.known ? (Storage.storeState === "sharing" ? qsTr("Sharing the files of your instances") : qsTr("Shared mods"))
                 : qsTr("%1 stored once").arg(qsTr("%Ln files", "", shareGroup.sharing.sharedFiles))
            description: !shareGroup.known ? qsTr("Portal checks your library shortly after it starts, and again when files are added to an instance.")
                       : shareGroup.sharing.sharedFiles > 0
                         ? qsTr("Each is used by more than one instance but stored once. %1 of shared files in total.").arg(SettingsText.bytes(shareGroup.sharing.sharedBytes))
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
                text: qsTr("Check again")
                tip: qsTr("Check every instance now instead of waiting for new files")
                onClicked: Storage.shareNow()
            }

            notes: [
                SettingsNote {
                    visible: Storage.storeState === "sharing"
                    iconName: "refresh-cw"
                    text: qsTr("Checking your instances. Only identical files are shared, and instances that are running are skipped.")
                },
                ProgressBar {
                    visible: Storage.storeState === "sharing"
                    width: parent.width
                    value: Storage.storeProgress
                },
                SettingsNote {
                    visible: shareGroup.known && (shareGroup.sharing.linked ?? 0) > 0
                    tone: "good"
                    text: qsTr("The last check found %1 stored twice. Sharing them freed %2.").arg(qsTr("%Ln files", "", shareGroup.sharing.linked ?? 0)).arg(SettingsText.bytes(shareGroup.sharing.freed ?? 0))
                },
                SettingsNote {
                    visible: shareGroup.known && shareGroup.sharing.paused === true
                    iconName: "pause"
                    text: qsTr("Paused while a game is running. It continues when the game closes.")
                },
                SettingsNote {
                    visible: shareGroup.known && shareGroup.sharing.paused !== true && shareGroup.sharing.waitingOnGames > 0
                    iconName: "gamepad-2"
                    text: qsTr("%1 running. Files are shared after the game closes.").arg(qsTr("%Ln instances are", "", shareGroup.sharing.waitingOnGames ?? 0))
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
            label: qsTr("Kept so you can restore them")
            description: {
                const held = shareGroup.sharing
                if (held.heldByBackups > 0 && held.heldElsewhere > 0)
                    return (Qt.platform.os === "windows" ? qsTr("Mods no instance uses any more. They're kept because undo (%1) or the recycle bin (%2) can still restore them, and deleted after that.") : qsTr("Mods no instance uses any more. They're kept because undo (%1) or the trash (%2) can still restore them, and deleted after that.")).arg(SettingsText.bytes(held.heldByBackups)).arg(SettingsText.bytes(held.heldElsewhere))
                if (held.heldByBackups > 0)
                    return qsTr("Mods no instance uses any more. They're kept so you can undo a mod update or go back to the last mods that worked, and deleted after that.")
                return (Qt.platform.os === "windows" ? qsTr("Mods no instance uses any more. They're kept while an instance or mod in the recycle bin, or a copy outside Portal, still uses them.") : qsTr("Mods no instance uses any more. They're kept while an instance or mod in the trash, or a copy outside Portal, still uses them."))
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
            label: qsTr("Unused files")
            description: qsTr("Stored files that nothing uses any more. Portal deletes them at its next check, in a few seconds.")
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
            description: qsTr("Copies of mods that were changed or damaged before Portal restored the original, in case the changes were yours. Portal never deletes them.")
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
            description: qsTr("Checks every stored file for damage. Damaged files are downloaded again, because every instance that shares them is affected.")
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
                    text: qsTr("Checked %1 (%2). No damage found.").arg(qsTr("%Ln files", "", shareGroup.check.entries ?? 0)).arg(SettingsText.bytes(shareGroup.check.bytes ?? 0))
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && shareGroup.check.repaired > 0
                    tone: "good"
                    text: qsTr("%Ln files were damaged and have been downloaded again for every instance that uses them.", "", shareGroup.check.repaired ?? 0)
                },
                SettingsNote {
                    visible: shareGroup.check.done === true && (shareGroup.check.spoilt ?? 0) > 0
                    text: qsTr("The replaced files are kept in case you changed them yourself.")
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
                    text: qsTr("Damaged: %1. Portal downloads them again when you're online.").arg((shareGroup.check.waiting ?? []).join(", "))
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
            label: qsTr("Clean up automatically")
            description: qsTr("Deletes old downloads, and Minecraft versions, their sounds and Java versions that none of your instances has needed for two weeks. They're downloaded again if needed. World backups that were cut off and can't be opened go too. Worlds, screenshots, settings, working backups and files you added are never touched.")
            keywords: "automatic housekeeping clean cleanup tidy unused old versions java libraries assets cache free space"
            checked: tidyGroup.tidy.on === true
            switchName: "housekeepingSwitch"
            onFlipped: on => Storage.setHousekeeping(on)
        }
        SettingRow {
            present: tidyGroup.tidy.on === true || tidyGroup.last !== null
            label: tidyGroup.last !== null ? qsTr("Last cleaned %1").arg(Format.agoInside(tidyGroup.last.at)) : qsTr("Nothing to clean so far")
            searchName: qsTr("What was cleaned up")
            description: tidyGroup.last !== null ? tidyGroup.what(tidyGroup.last)
                       : tidyGroup.tidy.lookedAt > 0 ? qsTr("Last checked %1. There was nothing to clean up.").arg(Format.agoInside(tidyGroup.tidy.lookedAt))
                       : qsTr("Portal checks a few minutes after it starts, but never while a game is running or something is downloading.")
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
                    text: qsTr("Nothing is deleted while you're offline, because it couldn't be downloaded again.")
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
                          ? qsTr("Next: %1, if nothing needs them for %Ln more days.", "", tidyGroup.soon[0].days).arg(tidyGroup.named(tidyGroup.soon.map(n => n.name), 4))
                          : ""
                },
                SettingsNote {
                    visible: (tidyGroup.tidy.away ?? []).length > 0
                    iconName: "hard-drive"
                    text: (tidyGroup.tidy.away ?? []).length > 0
                          ? (tidyGroup.tidy.away.length === 1 ? qsTr("%1 can't be found, maybe because its drive isn't plugged in. The files it needs are kept.").arg(tidyGroup.tidy.away[0])
                                                                 : qsTr("%Ln instances can't be found, maybe because their drive isn't plugged in. The files they need are kept.", "", tidyGroup.tidy.away.length))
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

        title: qsTr("Free up space")

        SettingsCacheRow {
            cacheKey: "downloads"
            label: qsTr("Downloaded packs and pictures")
            keywords: "cache clear delete free space temporary downloads modpack files icons"
            description: qsTr("Downloaded modpack files, pictures and pages from browsing, and maps of your worlds. They're downloaded or drawn again when needed. A big world's map takes a few minutes.")
        }
        SettingsCacheRow {
            cacheKey: "metadata"
            label: qsTr("Version lists")
            keywords: "cache clear delete free space temporary metadata versions meta"
            description: qsTr("Information about Minecraft and mod loader versions. It's downloaded again when needed, so you have to be online the next time you start a game.")
        }
        SettingsCacheRow {
            cacheKey: "logs"
            label: qsTr("Old logs and crash reports")
            keywords: "cache clear delete free space temporary logs crash reports"
            description: qsTr("Portal's logs, game logs and crash reports older than 30 days. Recent ones are kept.")
        }

        SettingRow {
            label: qsTr("Clear every cache")
            description: getBack.cutOff ? qsTr("You're offline, and most of this couldn't be downloaded again.")
                                        : qsTr("Clears everything above. Portal downloads what it needs again, so you have to be online the next time you start a game.")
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
            description: qsTr("Portal can back up your worlds before each launch and keep the newest few. You can turn this on for each instance in its Settings. Backups made by the FTB Backups 3 mod are counted here too.")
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
            id: trimRow
            objectName: "trimBackupsRow"
            present: Storage.worldBackups.length > 0
            label: qsTr("Clear old backups")
            description: Storage.trimBytes > 0
                         ? qsTr("Keeps the newest of each world and can free %1. Backups you asked Portal for by hand always stay.").arg(SettingsText.bytes(Storage.trimBytes))
                         : qsTr("Nothing to clear: no world has more than the newest ones you keep.")
            keywords: "trim prune clear old backups ftb worlds zip keep newest free space gigabytes"
            iconName: "brush-cleaning"

            Segmented {
                objectName: "keepBackups"
                options: [
                    { value: 1, label: qsTr("Keep %1").arg(1) },
                    { value: 3, label: qsTr("Keep %1").arg(3) },
                    { value: 5, label: qsTr("Keep %1").arg(5) }
                ]
                value: Storage.keepBackups
                onPicked: v => Storage.keepBackups = v
            }

            below: Column {
                x: -(trimRow.textInset + 16)
                width: trimRow.width

                Repeater {
                    model: Storage.worldBackups

                    SettingsSpaceRow {
                        required property var modelData
                        required property int index
                        readonly property string total: qsTr("%Ln backups", "", modelData.count)

                        width: parent ? parent.width : 0
                        first: index === 0
                        icon: modelData.icon
                        name: modelData.name
                        meta: modelData.broken > 0 ? qsTr("%1, %2").arg(total).arg(qsTr("%Ln cut off and unusable", "", modelData.broken)) : total
                        bytes: modelData.bytes
                        busy: Storage.working["trim:" + modelData.instanceId] !== undefined
                        actionName: "trimBackups"
                        actionText: modelData.freeCount > 0 ? qsTr("Free %1").arg(SettingsText.bytes(modelData.freeBytes)) : ""
                        actionTip: (Qt.platform.os === "windows" ? qsTr("Move %1 to the recycle bin") : qsTr("Move %1 to the trash")).arg(qsTr("%Ln old backups", "", modelData.freeCount))
                        onActed: Storage.trimBackups(modelData.instanceId)
                    }
                }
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

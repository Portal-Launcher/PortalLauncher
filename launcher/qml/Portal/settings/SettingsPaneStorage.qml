import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("Storage")
    intro: qsTr("What Portal keeps on your disk, and what you can get back.")

    readonly property var partNames: ({
        instances: { name: qsTr("Instances"), detail: qsTr("Your worlds, mods, resource packs and settings") },
        pool: { name: qsTr("Shared files"), detail: qsTr("Game files and mods that several instances use, stored once") },
        caches: { name: qsTr("Caches"), detail: qsTr("Things Portal can download or rebuild again") },
        java: { name: qsTr("Java"), detail: qsTr("The Java versions Portal manages for you") },
        backups: { name: qsTr("Backups"), detail: qsTr("Copies of your worlds, kept inside each instance") },
        archives: { name: qsTr("Archived instances"), detail: qsTr("Instances packed into one file each, out of your library") }
    })
    readonly property var cacheNames: ({
        downloads: { name: qsTr("Downloaded packs and pictures"), detail: qsTr("Modpack files Portal fetched to install them, and the icons shown while you browse. They download again when they are needed.") },
        metadata: { name: qsTr("Version lists"), detail: qsTr("What Portal knows about Minecraft and mod loader versions. Fetched again the next time they are needed, so the next start of a game has to be online.") },
        logs: { name: qsTr("Old logs and crash reports"), detail: qsTr("Portal's logs, game logs and crash reports older than 30 days. Recent ones are kept.") }
    })
    // Nothing has been measured yet. Measuring reads the whole library, so it waits until
    // this section is really on screen: the page is built ahead of time, long before anyone looks.
    readonly property bool unmeasured: !Storage.scanning && Storage.scannedAt <= 0

    function measureIfSeen() {
        if (visible)
            Storage.ensureScanned()
    }

    onVisibleChanged: measureIfSeen()
    // A turn later: the page decides whether a new section is near enough to be drawn right after it is built.
    Component.onCompleted: Qt.callLater(measureIfSeen)

    SettingsGroup {
        SettingRow {
            label: Storage.scanning || pane.unmeasured ? qsTr("Measuring") : qsTr("Portal uses %1").arg(SettingsText.bytes(Storage.totalBytes))
            description: Storage.scanning || pane.unmeasured ? qsTr("Adding up every folder. Big libraries take a moment.") : qsTr("Measured %1.").arg(Format.ago(Storage.scannedAt).toLowerCase())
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
        function onArchived(instanceId, name, freed) {
            if (!instancesDialog.opened)
                SettingsUi.offerUndo(qsTr("Archived %1, %2 freed").arg(name).arg(SettingsText.bytes(freed)), () => Storage.restore("ar-" + instanceId))
        }
        function onRestored(name) {
            if (!instancesDialog.opened)
                App.toast("success", qsTr("%1 is back").arg(name), qsTr("It is in your library again."))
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
                       : qsTr("%1 using %2 between them.").arg(Format.count(Storage.instances.length, qsTr("1 instance"), qsTr("%1 instances"))).arg(SettingsText.bytes(Storage.instancesBytes))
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
                        onArchive: Storage.archive(modelData.instanceId)
                        onRecycle: Storage.moveToRecycleBin(modelData.instanceId)
                    }
                }
            }
        }

        SettingRow {
            label: qsTr("Not played in %1 months").arg(Storage.staleMonths)
            description: Storage.staleInstances.length > 0
                         ? qsTr("%1 using %2. Archiving packs each into one smaller file.").arg(Format.count(Storage.staleInstances.length, qsTr("1 instance"), qsTr("%1 instances"))).arg(SettingsText.bytes(Storage.staleBytes))
                         : Storage.longestIdle ? qsTr("Nothing yet. The longest untouched is %1, idle for %2.").arg(Storage.longestIdle.name).arg(Format.count(Storage.longestIdle.idleDays, qsTr("1 day"), qsTr("%1 days")))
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
            description: qsTr("%1 packed into %2. Restore one and it returns to your library as it was.").arg(Format.count(Storage.archives.length, qsTr("1 instance"), qsTr("%1 instances"))).arg(SettingsText.bytes(Storage.archivesBytes))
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
        title: qsTr("Get space back")

        SettingRow {
            id: reclaimRow

            readonly property string phase: Storage.reclaimState

            label: qsTr("Reclaim space from duplicate files")
            description: qsTr("Instances often contain the same mods and game files. Portal can keep one copy of each and let the instances share it. Nothing changes inside the game.")
            keywords: "duplicate dedupe reclaim free space copies hard link"
            iconName: "copy-minus"

            // The numbers are known: the look for duplicates has been done.
            readonly property bool found: phase === "planned" && Storage.duplicateBytes > 0

            // Looking reads every mod and pack, so it is asked for; reclaiming is the second press.
            Button {
                objectName: "reclaimButton"
                variant: reclaimRow.found ? "primary" : "secondary"
                enabled: reclaimRow.phase !== "working" && reclaimRow.phase !== "planning"
                busy: reclaimRow.phase === "working" || reclaimRow.phase === "planning"
                iconName: reclaimRow.phase === "idle" ? "search" : ""
                text: reclaimRow.phase === "planning" ? qsTr("Looking")
                    : reclaimRow.phase === "working" ? qsTr("Reclaiming")
                    : reclaimRow.found ? qsTr("Reclaim %1").arg(SettingsText.bytes(Storage.duplicateBytes))
                    : reclaimRow.phase === "idle" ? qsTr("Look for duplicates")
                    : qsTr("Look again")
                onClicked: reclaimRow.found ? Storage.reclaim() : Storage.findDuplicates()
            }

            notes: [
                SettingsNote {
                    visible: reclaimRow.phase === "planning"
                    busy: true
                    text: qsTr("Comparing the mods and packs of every instance.")
                },
                SettingsNote {
                    visible: reclaimRow.found
                    iconName: "files"
                    text: qsTr("Found %1 stored more than once. Nothing has been changed yet.").arg(Format.count(Storage.duplicateFiles, qsTr("1 file"), qsTr("%1 files")))
                },
                SettingsNote {
                    visible: reclaimRow.phase === "planned" && Storage.duplicateBytes <= 0
                    tone: "good"
                    text: qsTr("No duplicate files. Every shared file is already stored once.")
                },
                ProgressBar {
                    visible: reclaimRow.phase === "working" || reclaimRow.phase === "planning"
                    width: parent.width
                    value: Storage.reclaimProgress
                },
                SettingsNote {
                    visible: reclaimRow.phase === "done"
                    tone: "good"
                    text: qsTr("Freed %1. Those files are now stored once and shared.").arg(SettingsText.bytes(Storage.reclaimedBytes))
                }
            ]
        }

        Repeater {
            model: Storage.caches

            SettingRow {
                id: cacheRow

                required property var modelData

                label: pane.cacheNames[modelData.key].name
                description: pane.cacheNames[modelData.key].detail
                keywords: "cache clear delete free space temporary"

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: SettingsText.bytes(cacheRow.modelData.bytes)
                    tabular: true
                    color: cacheRow.modelData.bytes > 0 ? Theme.text : Theme.textDim
                }
                Button {
                    objectName: "clearCache-" + cacheRow.modelData.key
                    size: "sm"
                    enabled: cacheRow.modelData.bytes > 0
                    text: qsTr("Clear")
                    onClicked: Storage.clearCache(cacheRow.modelData.key)
                }
            }
        }

        SettingRow {
            label: qsTr("Clear every cache")
            description: qsTr("Does all of the above in one go. Portal fetches what it needs again, so the next start of a game has to be online.")
            keywords: "cache clear all delete free space"

            Button {
                objectName: "clearAllCaches"
                enabled: Storage.cachesBytes > 0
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

            notes: SettingsNote {
                iconName: "archive"
                text: Storage.scanning || pane.unmeasured ? qsTr("Counting the backups.")
                    : Storage.backupCount > 0 ? qsTr("%1 on disk right now, using %2.").arg(Format.count(Storage.backupCount, qsTr("1 backup"), qsTr("%1 backups"))).arg(SettingsText.bytes(Storage.backupsBytes))
                    : qsTr("No backups on disk right now.")
            }
        }
    }
}

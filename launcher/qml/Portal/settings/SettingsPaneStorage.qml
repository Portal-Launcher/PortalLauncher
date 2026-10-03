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
        pool: { name: qsTr("Shared download pool"), detail: qsTr("Game files and mods that several instances use, stored once") },
        caches: { name: qsTr("Caches"), detail: qsTr("Things Portal can download or rebuild again") },
        java: { name: qsTr("Java"), detail: qsTr("The Java versions Portal manages for you") },
        backups: { name: qsTr("Backups"), detail: qsTr("Copies of worlds and settings made before risky changes") },
        archives: { name: qsTr("Archived instances"), detail: qsTr("Instances packed into one file each, out of your library") }
    })
    // Instance that is waiting for a second click on Delete.
    property string confirmId: ""
    // The accent stays for the one button that does something; the chart borrows
    // its other colors.
    readonly property var partColors: ({
        instances: Theme.series[2], pool: Theme.series[1], caches: Theme.series[3], java: Theme.series[4],
        backups: Theme.series[0], archives: Theme.textDim
    })

    readonly property var cacheNames: ({
        icons: { name: qsTr("Pictures of mods and packs"), detail: qsTr("Icons and screenshots shown while you browse. They download again as you look around.") },
        metadata: { name: qsTr("Version lists"), detail: qsTr("What Portal knows about Minecraft and mod loader versions. Rebuilt the next time Portal starts.") },
        launch: { name: qsTr("Launch cache"), detail: qsTr("Saved startup work from the runtime boost. The next start of each instance is slower, once.") },
        downloads: { name: qsTr("Unfinished downloads"), detail: qsTr("Pieces of downloads that were interrupted. Safe to remove.") },
        logs: { name: qsTr("Old logs and crash reports"), detail: qsTr("Game logs older than 30 days. Recent ones are kept.") }
    })
    readonly property var keepOptions: [
        { value: 3, label: qsTr("The last 3") },
        { value: 5, label: qsTr("The last 5") },
        { value: 10, label: qsTr("The last 10") },
        { value: 0, label: qsTr("All of them") }
    ]

    SettingsGroup {
        SettingRow {
            label: Storage.scanning ? qsTr("Measuring") : qsTr("Portal uses %1").arg(SettingsText.bytes(Storage.totalBytes))
            description: Storage.scanning ? qsTr("Adding up every folder. Big libraries take a moment.") : qsTr("Measured %1.").arg(Format.ago(Storage.scannedAt).toLowerCase())
            keywords: "disk space usage size storage drive gigabytes instances pool caches java backups"

            Button {
                objectName: "storageRescan"
                busy: Storage.scanning
                iconName: "rotate-cw"
                text: qsTr("Measure again")
                onClicked: Storage.rescan()
            }

            below: SettingsUsageBar {
                loading: Storage.scanning
                parts: Storage.parts.map(p => ({ key: p.key, bytes: p.bytes, name: pane.partNames[p.key].name, detail: pane.partNames[p.key].detail, color: pane.partColors[p.key] }))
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
        function onDeletedInstance(name, freed) {
            if (!instancesDialog.opened)
                App.toast("success", qsTr("Deleted %1").arg(name), qsTr("%1 freed.").arg(SettingsText.bytes(freed)))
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

                        width: parent.width
                        row: modelData
                        maxBytes: Storage.instances.length > 0 ? Storage.instances[0].bytes : 1
                        first: index === 0
                        confirming: pane.confirmId === modelData.instanceId
                        progress: Storage.working[modelData.instanceId] ?? -1
                        onArchive: Storage.archive(modelData.instanceId)
                        onRemove: pane.confirmId = modelData.instanceId
                        onCancelRemove: pane.confirmId = ""
                        onConfirmRemove: {
                            pane.confirmId = ""
                            Storage.deleteInstance(modelData.instanceId)
                        }
                    }
                }
            }
        }

        SettingRow {
            label: qsTr("Not played in %1 months").arg(Storage.staleMonths)
            description: Storage.staleInstances.length > 0
                         ? qsTr("%1 using %2. Archiving them would free about %3.").arg(Format.count(Storage.staleInstances.length, qsTr("1 instance"), qsTr("%1 instances"))).arg(SettingsText.bytes(Storage.staleBytes)).arg(SettingsText.bytes(Storage.staleFreeable))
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

            Button {
                objectName: "reclaimButton"
                visible: reclaimRow.phase !== "done"
                variant: "primary"
                enabled: Storage.duplicateBytes > 0 && reclaimRow.phase !== "working"
                busy: reclaimRow.phase === "working"
                text: Storage.duplicateBytes > 0 ? qsTr("Reclaim %1").arg(SettingsText.bytes(Storage.duplicateBytes)) : qsTr("Nothing to reclaim")
                onClicked: Storage.reclaim()
            }

            notes: [
                SettingsNote {
                    visible: reclaimRow.phase === "idle" && Storage.duplicateBytes > 0
                    iconName: "files"
                    text: qsTr("Found %1 stored more than once.").arg(Format.count(Storage.duplicateFiles, qsTr("1 file"), qsTr("%1 files")))
                },
                SettingsNote {
                    visible: reclaimRow.phase === "idle" && Storage.duplicateBytes <= 0
                    tone: "good"
                    text: qsTr("No duplicate files. Every shared file is already stored once.")
                },
                ProgressBar {
                    visible: reclaimRow.phase === "working"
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
            description: qsTr("Does all of the above in one go. Portal feels slower for a few minutes while it rebuilds what it needs.")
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

        SettingsSelectRow {
            id: keepRow

            readonly property var trim: Storage.trimPreview(Storage.keepBackups)

            label: qsTr("Backups to keep for each instance")
            description: qsTr("Portal copies a world before a risky change and your game settings before each sync. Older copies are removed the next time Portal starts.")
            keywords: "backup retention keep delete old history worlds"
            selectWidth: 150
            value: Storage.keepBackups
            options: pane.keepOptions
            onPicked: v => {
                const before = Storage.keepBackups
                Storage.keepBackups = v
                const cut = Storage.trimPreview(v)
                if (cut.count > 0)
                    SettingsUi.offerUndo(qsTr("%1 will be removed at the next start").arg(Format.count(cut.count, qsTr("1 older backup"), qsTr("%1 older backups"))), () => Storage.keepBackups = before)
            }

            notes: [
                SettingsNote {
                    visible: keepRow.trim.count === 0
                    iconName: "archive"
                    text: qsTr("%1 on disk right now, using %2.").arg(Format.count(Storage.backupCount, qsTr("1 backup"), qsTr("%1 backups"))).arg(SettingsText.bytes(Storage.backupsBytes))
                },
                SettingsNote {
                    visible: keepRow.trim.count > 0
                    tone: "warning"
                    text: qsTr("This removes %1 (%2) the next time Portal starts. Change it back before then and nothing is lost.").arg(Format.count(keepRow.trim.count, qsTr("1 older backup"), qsTr("%1 older backups"))).arg(SettingsText.bytes(keepRow.trim.bytes))
                }
            ]
        }
    }
}

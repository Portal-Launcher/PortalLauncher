import QtQuick
import Portal
import Portal.Backend
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("Experimental")
    intro: qsTr("New features that work but are still being tested. They stay off until you turn them on.")

    function measureIfSeen() {
        if (visible)
            Storage.ensureScanned()
    }

    onVisibleChanged: measureIfSeen()
    Component.onCompleted: measureIfSeen()

    readonly property var kinds: ({
        "worlds": { icon: "globe", name: qsTr("Worlds"), idle: qsTr("Unused space in them goes too") },
        "instances": { icon: "box", name: qsTr("Instance files"), idle: qsTr("Configs, screenshots and what mods keep") },
        "mods": { icon: "puzzle", name: qsTr("Mods, resource packs and shaders"), idle: qsTr("Most are small already") },
        "game": { icon: "pickaxe", name: qsTr("Minecraft and Java"), idle: qsTr("Libraries, sounds and languages") }
    })

    SettingsGroup {
        title: qsTr("Smaller everything")
        visible: Storage.canBeSmaller

        SettingsToggleRow {
            label: qsTr("Keep everything small automatically")
            description: qsTr("Windows keeps your files packed on the drive and hands games the same files as always. Portal packs new and changed ones while nothing else is going on, together with automatic cleanup.")
            keywords: "experimental compress shrink smaller storage space disk worlds saves mods instances java assets libraries ntfs lzx"
            checked: Storage.keepsSmall
            switchName: "smallerSwitch"
            onFlipped: on => Storage.keepsSmall = on

            notes: [
                SettingsNote {
                    iconName: "shield-check"
                    text: qsTr("Every chunk of a world is compared before the old file goes. Worlds that are open are left alone.")
                },
                SettingsNote {
                    iconName: "gauge"
                    text: qsTr("Files that would hardly get smaller stay as they are, so games don't start slower for nothing.")
                }
            ]
        }

        SettingRow {
            id: all

            label: qsTr("Your files")
            searchName: qsTr("Make everything smaller")
            description: Storage.smaller.length > 0 ? qsTr("You can undo this at any time. Windows unpacks a file by itself when a game changes it.")
                                                    : qsTr("Looking through your files.")
            keywords: "compress pack now unpack undo worlds mods instances java"
            iconName: "hard-drive"

            Button {
                objectName: "makeAllSmaller"
                visible: Storage.smaller.length > 0
                size: "sm"
                text: Storage.pressing ? qsTr("Stop") : qsTr("Shrink everything")
                tip: Storage.pressing ? qsTr("Stop here. What is done stays done.") : qsTr("Go through all of these now")
                onClicked: Storage.pressing ? Storage.stopPressing() : Storage.makeSmaller("")
            }

            below: Column {
                x: -(all.textInset + 16)
                width: all.width

                Repeater {
                    model: Storage.smaller

                    SettingsSpaceRow {
                        required property var modelData
                        required property int index
                        readonly property var progress: Storage.working["press:" + modelData.key]
                        readonly property var kind: pane.kinds[modelData.key]

                        width: parent ? parent.width : 0
                        first: index === 0
                        iconName: kind.icon
                        name: kind.name
                        meta: progress > 0 ? qsTr("Working, %1%").arg(Math.round(progress * 100))
                            : progress !== undefined ? qsTr("Waiting")
                            : modelData.pressed > 0 ? qsTr("Down from %1").arg(SettingsText.bytes(modelData.were))
                            : kind.idle
                        bytes: modelData.bytes
                        actionName: "makeSmaller_" + modelData.key
                        actionText: Storage.pressing ? "" : qsTr("Shrink")
                        actionTip: qsTr("Pack what is not packed yet")
                        onActed: Storage.makeSmaller(modelData.key)
                        otherName: "makePlain_" + modelData.key
                        otherText: !Storage.pressing && modelData.pressed > 0 ? qsTr("Undo") : ""
                        otherTip: qsTr("Unpack them. They take %1 then.").arg(SettingsText.bytes(modelData.were))
                        onOtherActed: Storage.makePlain(modelData.key)
                        actionWidth: 140
                        idleText: ""
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("Smaller backups")

        SettingsToggleRow {
            label: qsTr("Shrink old backups automatically")
            description: qsTr("Backups of the same world are nearly identical. Portal stores what they share once, and only the differences after that. It does this while nothing else is going on, together with automatic cleanup.")
            keywords: "experimental shrink compress backups ftb worlds smaller space zstd dedupe deduplicate"
            checked: Storage.shrinksByItself
            switchName: "shrinkSwitch"
            onFlipped: on => Storage.shrinksByItself = on

            notes: [
                SettingsNote {
                    iconName: "shield-check"
                    text: qsTr("Before a zip is removed, Portal rebuilds it and checks that every byte is the same.")
                },
                SettingsNote {
                    iconName: "archive"
                    text: qsTr("The newest backup of each world stays a normal zip.")
                }
            ]
        }

        SettingRow {
            id: rows

            label: qsTr("Your backups")
            searchName: qsTr("Shrink old backups")
            description: Storage.shrinking.length > 0 ? qsTr("You can restore shrunk backups as usual, or turn them back into zips. Other programs, and the FTB Backups mod, only see the zips.")
                       : Storage.scanning || Storage.scannedAt <= 0 ? qsTr("Looking through your backups.")
                       : qsTr("Nothing to shrink yet. A world needs at least two backups.")
            keywords: "shrink backups now zip restore unshrink put back"
            iconName: "archive"

            below: Column {
                x: -(rows.textInset + 16)
                width: rows.width

                Repeater {
                    model: Storage.shrinking

                    SettingsSpaceRow {
                        id: row

                        required property var modelData
                        required property int index
                        readonly property var progress: Storage.working["shrink:" + modelData.instanceId]
                        readonly property bool works: progress !== undefined
                        readonly property string shrunk: qsTr("%Ln shrunk", "", modelData.count)

                        width: parent ? parent.width : 0
                        first: index === 0
                        icon: modelData.icon
                        name: modelData.name
                        meta: works ? qsTr("Working, %1%").arg(Math.round(progress * 100))
                            : modelData.count === 0 ? qsTr("%Ln can be shrunk", "", modelData.more)
                            : modelData.more > 0 ? qsTr("%1, %2").arg(shrunk).arg(qsTr("%Ln can be shrunk", "", modelData.more))
                            : qsTr("%1, down from %2").arg(shrunk).arg(SettingsText.bytes(modelData.were))
                        bytes: modelData.bytes + modelData.moreBytes
                        actionName: works ? "stopShrinking" : "shrinkBackups"
                        actionText: works ? qsTr("Stop") : modelData.more > 0 ? qsTr("Shrink") : ""
                        actionTip: works ? qsTr("Stop here. What is done stays done.") : qsTr("Shrink the older backups of this instance")
                        onActed: works ? Storage.stopShrinking(modelData.instanceId) : Storage.shrinkBackups(modelData.instanceId)
                        otherName: "unshrinkBackups"
                        otherText: !works && modelData.count > 0 ? qsTr("Turn back") : ""
                        otherTip: qsTr("Make them zips again. They take %1 then.").arg(SettingsText.bytes(modelData.were))
                        onOtherActed: Storage.unshrinkBackups(modelData.instanceId)
                    }
                }
            }
        }
    }
}

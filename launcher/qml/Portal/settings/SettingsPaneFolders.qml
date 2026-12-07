import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("Folders")
    intro: qsTr("Where your instances are on this PC, and where Portal keeps everything else.")

    readonly property var more: SettingsUi.more

    // A folder the system file manager can open.
    function fileUrl(path) {
        const forward = String(path).replace(/\\/g, "/")
        return forward.startsWith("/") ? "file://" + forward : "file:///" + forward
    }

    facts: SettingsFacts {
        SettingsFact {
            label: qsTr("Instances")
            value: String(Library.count)
            detailIsPath: Settings.instanceFolders.length === 1
            detail: Settings.instanceFolders.length > 1 ? qsTr("in %1 folders").arg(Settings.instanceFolders.length)
                  : Settings.instanceFolders.length === 1 ? Settings.instanceFolders[0].path : ""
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
                // The drive answered nothing when it was counted: unplugged, or a share that is down.
                readonly property bool driveGone: modelData.drive !== undefined && modelData.totalBytes === 0 && modelData.instanceCount === 0

                label: modelData.path
                labelWrap: false
                description: (modelData.instanceCount === 0 ? qsTr("No instances yet") : Format.count(modelData.instanceCount, qsTr("1 instance"), qsTr("%1 instances")) + (modelData.bytes > 0 ? ", " + SettingsText.bytes(modelData.bytes) : ""))
                             + (modelData.primary ? ". " + qsTr("New instances go here.") : "")
                keywords: "folder path drive disk location instances where my " + modelData.drive
                textMinimum: 280

                badges: SettingsTag {
                    visible: folderRow.modelData.primary && Settings.instanceFolders.length > 1
                    text: qsTr("Default")
                    tone: Theme.accentText
                    filled: true
                }

                notes: [
                    SettingsNote {
                        visible: folderRow.driveGone
                        tone: "danger"
                        text: qsTr("Portal cannot reach this folder. If it is on a drive that is unplugged, plug it in and its instances come back.")
                    },
                    Row {
                        visible: !folderRow.driveGone && folderRow.modelData.totalBytes > 0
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
                ]

                IconButton {
                    objectName: "openFolder" + folderRow.index
                    extent: 28
                    iconName: "folder-open"
                    iconSize: 14
                    enabled: !folderRow.driveGone
                    tip: qsTr("Open in Explorer")
                    onClicked: App.openExternal(pane.fileUrl(folderRow.modelData.path))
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
            keywords: "folder path drive location new add instances where second disk"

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
            label: qsTr("Mods folder")
            description: qsTr("A shared place for mod files. Portal looks here, next to your browser's downloads, when a mod has to be fetched by hand.")
            keywords: "folder path mods central directory shared"
            store: pane.more
            settingKey: "modsDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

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
            description: qsTr("The Java versions Portal downloads are unpacked here.")
            keywords: "folder path java jre directory runtime"
            store: pane.more
            settingKey: "javaDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

        SettingsTextRow {
            label: qsTr("Skins")
            description: qsTr("The skins in your wardrobe. Skins already saved stay in the old folder.")
            keywords: "folder path skins wardrobe directory"
            store: pane.more
            settingKey: "skinsDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }
    }

    SettingsGroup {
        title: qsTr("Programs")

        SettingsTextRow {
            label: qsTr("Editor for component files")
            description: qsTr("The program that opens when you edit a customized component of an instance. Empty uses whatever Windows opens .json files with.")
            keywords: "json editor text external tool notepad code component program"
            store: pane.more
            settingKey: "jsonEditor"
            browse: "program"
            mono: true
            fieldWidth: 330
            placeholder: qsTr("The Windows default")
        }
    }
}

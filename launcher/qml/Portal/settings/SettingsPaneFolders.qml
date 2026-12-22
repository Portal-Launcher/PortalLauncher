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

        SettingRow {
            objectName: "instanceFoldersRow"
            label: qsTr("Instance folders")
            description: Settings.instanceFolders.length > 1 ? qsTr("Portal reads instances from all of these. New ones go to the default folder.")
                       : qsTr("Every instance is in this folder. Add a second one for another drive; instances already in it show up in your library.")
            keywords: "folder path drive disk location directory where saved stored second add new"
            answers: qsTr("where are my instances; instances folder; where instances are saved; instance location; move instances to another drive")
            settingKey: ""

            Button {
                objectName: "addFolderButton"
                iconName: "folder-plus"
                text: qsTr("Add folder")
                tip: qsTr("Pick a folder; instances already in it join your library")
                onClicked: Settings.addInstanceFolder()
            }

            below: Column {
                width: parent ? parent.width : 0

                Repeater {
                    model: Settings.instanceFolders

                    SettingsFolderEntry {
                        required property var modelData
                        folder: modelData
                        count: Settings.instanceFolders.length
                    }
                }
            }
        }
    }
    SettingsGroup {
        title: qsTr("Other folders")
        caption: (Qt.platform.os === "windows" ? qsTr("Where Portal keeps the rest. A path that does not start with a drive letter is inside Portal's own data folder.") : qsTr("Where Portal keeps the rest. A path that does not start with a slash is inside Portal's own data folder."))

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
            label: qsTr("Icons folder")
            description: qsTr("Instance icons you add yourself are copied here.")
            keywords: "folder path icons directory"
            store: pane.more
            settingKey: "iconsDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

        SettingsTextRow {
            label: qsTr("Java folder")
            description: qsTr("The Java versions Portal downloads are unpacked here.")
            keywords: "folder path java jre directory runtime"
            store: pane.more
            settingKey: "javaDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

        SettingsTextRow {
            label: qsTr("Skins folder")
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
            description: (Qt.platform.os === "windows" ? qsTr("The program that opens when you edit a customized component of an instance. Empty uses whatever Windows opens .json files with.") : qsTr("The program that opens when you edit a customized component of an instance. Empty uses whatever your system opens .json files with."))
            keywords: "json editor text external tool notepad code component program"
            store: pane.more
            settingKey: "jsonEditor"
            browse: "program"
            mono: true
            fieldWidth: 330
            placeholder: (Qt.platform.os === "windows" ? qsTr("The Windows default") : qsTr("The system's default"))
        }
    }
}

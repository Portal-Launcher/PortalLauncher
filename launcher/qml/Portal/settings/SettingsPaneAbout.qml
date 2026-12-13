import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("About")
    intro: qsTr("The version you are running, and the people and projects Portal stands on.")

    readonly property var linkNames: ({
        site: { name: qsTr("Website"), detail: "portallauncher.com", icon: "globe" },
        docs: { name: qsTr("Documentation"), detail: qsTr("What Portal does and how to use it"), icon: "book-open" },
        source: { name: qsTr("Source code"), detail: qsTr("Read it, build it, or send a fix"), icon: "code" },
        issues: { name: qsTr("Report a problem"), detail: qsTr("Tell us what went wrong. Logs help a lot."), icon: "bug" }
    })
    // What the build says about itself, leaving out whatever it does not know.
    readonly property var buildFacts: [Settings.channelName, Settings.buildCommit, Settings.buildDate].filter(t => t.length > 0)
    readonly property string details: "Portal Launcher " + App.version + (buildFacts.length > 0 ? " (" + buildFacts.join(", ") + ")" : "") + "\nQt " + Settings.qtVersion + ", " + Settings.platformName

    TextEdit {
        id: clipboard
        visible: false
    }

    // The license is long; it is only read and laid out when someone asks for it.
    Loader {
        id: licenseDialog
        active: false
        source: active ? "SettingsLicenseDialog.qml" : ""
        onLoaded: item.open()
    }

    SettingsGroup {
        SettingRow {
            label: qsTr("Portal Launcher %1").arg(App.version)
            searchName: qsTr("Portal's version")
            description: [Settings.channelName.length > 0 ? qsTr("%1 channel.").arg(Settings.channelName.charAt(0).toUpperCase() + Settings.channelName.slice(1)) : "",
                          Settings.buildDate.length > 0 ? qsTr("Built %1.").arg(Settings.buildDate) : ""].filter(t => t.length > 0).join(" ")
            keywords: "version build about release channel commit"

            lead: Image {
                width: 44
                height: 44
                source: "../images/logo-128.png"
                sourceSize: Qt.size(88, 88)
                mipmap: true
            }

            notes: [
                Label {
                    text: (Settings.buildCommit.length > 0 ? Settings.buildCommit + "  /  " : "") + "Qt " + Settings.qtVersion + "  /  " + Settings.platformName
                    role: "meta"
                    color: Theme.textDim
                },
                Label {
                    visible: text.length > 0
                    width: parent.width
                    text: Settings.copyright.split("\n").map(line => line.trim()).filter(line => line.length > 0).join(", ")
                    role: "small"
                    color: Theme.textDim
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            ]

            Button {
                objectName: "copyDetails"
                iconName: "copy"
                text: qsTr("Copy details")
                tip: qsTr("For pasting into a bug report")
                onClicked: {
                    clipboard.text = pane.details
                    clipboard.selectAll()
                    clipboard.copy()
                    App.toast("success", qsTr("Version details copied"), "")
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("What is new")

        Repeater {
            model: Settings.releaseNotes

            SettingRow {
                id: release

                required property var modelData
                required property int index

                label: qsTr("Version %1").arg(modelData.version)
                searchName: qsTr("What is new")
                keywords: "changelog release notes new " + modelData.notes.join(" ")

                present: Settings.has.releaseNotes === true

                badges: SettingsTag {
                    visible: release.modelData.version === App.version
                    text: qsTr("Installed")
                    tone: Theme.accentText
                    filled: true
                }

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: release.modelData.date
                    role: "small"
                    color: Theme.textDim
                }

                below: Column {
                    width: parent.width
                    spacing: 7

                    Repeater {
                        model: release.modelData.notes

                        Item {
                            required property string modelData

                            width: parent.width
                            height: line.height

                            Rectangle {
                                x: 2
                                y: 7
                                width: 4
                                height: 4
                                radius: 2
                                color: Theme.textDim
                            }
                            Label {
                                id: line
                                x: 16
                                width: parent.width - x
                                text: parent.modelData
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                lineHeight: 1.3
                            }
                        }
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("Credits and licenses")

        SettingRow {
            label: qsTr("Portal is free software")
            description: qsTr("It is built on Prism Launcher and released under the same license, GPL-3.0. You may use it, study it, change it and share it.")
            keywords: "license gpl open source free software prism launcher multimc credits"
            iconName: "scale"

            Button {
                objectName: "viewLicense"
                text: qsTr("Read the license")
                onClicked: {
                    if (licenseDialog.item)
                        licenseDialog.item.open()
                    else
                        licenseDialog.active = true
                }
            }
        }

        Repeater {
            model: Settings.credits

            SettingRow {
                required property var modelData

                label: modelData.name
                searchName: qsTr("Credits")
                description: modelData.detail
                keywords: "credits license thanks people developers " + modelData.license
                minimumHeight: 52

                SettingsTag {
                    visible: modelData.license.length > 0
                    text: modelData.license
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("Links")

        Repeater {
            model: Settings.links

            SettingRow {
                id: linkRow

                required property var modelData

                label: pane.linkNames[modelData.key].name
                searchName: qsTr("Website, documentation and bug reports")
                description: pane.linkNames[modelData.key].detail
                keywords: "link website help support " + modelData.url
                iconName: pane.linkNames[modelData.key].icon
                minimumHeight: 52

                Button {
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("Open")
                    trailingIconName: "arrow-up-right"
                    tip: linkRow.modelData.url
                    Accessible.name: qsTr("Open %1 in your browser").arg(linkRow.label)
                    onClicked: App.openExternal(linkRow.modelData.url)
                }
            }
        }
    }
}

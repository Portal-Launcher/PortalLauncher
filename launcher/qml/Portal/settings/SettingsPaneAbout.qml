import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("About")
    intro: qsTr("The version you are running, what changed, and the people and projects Portal stands on.")

    readonly property var linkNames: ({
        site: { name: qsTr("Website"), detail: "portallauncher.com", icon: "globe" },
        docs: { name: qsTr("Documentation"), detail: qsTr("Guides for sharing, moving from another launcher, and more"), icon: "book-open" },
        source: { name: qsTr("Source code"), detail: qsTr("Read it, build it, or send a fix"), icon: "code" },
        issues: { name: qsTr("Report a problem"), detail: qsTr("Tell us what went wrong. Logs help a lot."), icon: "bug" }
    })
    readonly property string details: "Portal Launcher " + App.version + " (" + Settings.updateChannel + ", " + Settings.buildCommit + ", " + Settings.buildDate + ")\nQt " + Settings.qtVersion + ", " + Settings.platformName

    TextEdit {
        id: clipboard
        visible: false
    }

    SettingsGroup {
        SettingRow {
            label: qsTr("Portal Launcher %1").arg(App.version)
            description: (Settings.updateChannel === "beta" ? qsTr("Beta channel") : qsTr("Stable channel")) + ". " + qsTr("Built %1.").arg(Settings.buildDate)
            keywords: "version build about release channel commit"

            lead: Image {
                width: 44
                height: 44
                source: "../images/logo-128.png"
                sourceSize: Qt.size(88, 88)
                mipmap: true
            }

            notes: Label {
                text: Settings.buildCommit + "  /  Qt " + Settings.qtVersion + "  /  " + Settings.platformName
                role: "meta"
                color: Theme.textDim
            }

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
                keywords: "changelog release notes new " + modelData.notes.join(" ")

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
                text: qsTr("View licenses")
                onClicked: App.openLegacy("about", "licenses")
            }
        }

        Repeater {
            model: Settings.credits

            SettingRow {
                required property var modelData

                label: modelData.name
                description: modelData.detail
                keywords: "credits license thanks " + modelData.license
                minimumHeight: 52

                SettingsTag {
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

import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("About")
    intro: qsTr("The version you are running, and the people and projects Portal stands on.")

    readonly property var linkNames: ({
        site: { name: qsTr("Website"), detail: "portallauncher.com", icon: "globe", words: "" },
        docs: { name: qsTr("Help"), detail: qsTr("Guides and answers on portallauncher.com"), icon: "book-open", words: "documentation docs guide guides wiki how to faq" },
        discord: { name: qsTr("Discord"), detail: qsTr("Ask a quick question or find people to play with"), icon: "message-circle", words: "discord community chat server question friends" },
        source: { name: qsTr("Source code"), detail: qsTr("Read it, build it, or send a fix"), icon: "code", words: "" },
        issues: { name: qsTr("Report a problem"), detail: qsTr("Tell us what went wrong. Logs help a lot."), icon: "bug", words: "" }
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

    // Portal's own log and crash reports. Words with "old" in them ("folder", "older") are kept out of these rows on
    // purpose: search reads every row, and "old crash reports" means the cleanup row in Storage.
    property string savedReport: ""
    property string saveError: ""

    PortalReportDialog {
        id: reportDialog
    }

    Connections {
        target: Diagnostics
        function onSaved(path, error) {
            pane.savedReport = path
            pane.saveError = error
            if (path.length > 0)
                App.toast("success", qsTr("Report saved"), qsTr("It is in your Downloads. Nothing was sent."))
            else
                App.toast("error", qsTr("The report was not saved"), error)
        }
    }

    Component.onCompleted: Diagnostics.refresh()

    SettingsGroup {
        title: qsTr("When something goes wrong")

        SettingRow {
            label: qsTr("Portal's log")
            description: qsTr("Everything Portal noted since it started. Sign-in tokens, your account names and this PC's user name are taken out before it is shown, copied or shared.")
            keywords: "launcher log logs diagnostics debug troubleshoot share upload mclogs paste support help"
            iconName: "file-text"

            notes: Label {
                visible: Diagnostics.logCount > 0
                text: qsTr("%1 kept, %2 in all").arg(Format.count(Diagnostics.logCount, qsTr("1 session"), qsTr("%1 sessions")))
                                               .arg(SettingsText.bytes(Diagnostics.logBytes))
                role: "small"
                color: Theme.textDim
            }

            Button {
                objectName: "viewLauncherLog"
                text: qsTr("View")
                tip: qsTr("See it as it would be shared, then copy or share it")
                onClicked: reportDialog.openFor("log", {})
            }
            IconButton {
                iconName: "folder-open"
                tip: qsTr("Show the log files")
                onClicked: Diagnostics.open("logs")
            }
        }

        SettingRow {
            id: crashRow

            readonly property var newest: Diagnostics.crashes.length > 0 ? Diagnostics.crashes[0] : null

            label: qsTr("Crash reports")
            description: newest !== null ? qsTr("Portal last closed unexpectedly %1. %2").arg(Format.ago(newest.when).toLowerCase()).arg(newest.cause)
                                         : qsTr("Portal has not crashed. If it ever does, a report is written as it happens and Home tells you on the next start.")
            keywords: "crash crashed crashes report reports closed unexpectedly stopped working minidump dump diagnostics"
            iconName: "triangle-alert"

            Button {
                objectName: "viewLatestCrash"
                visible: crashRow.newest !== null
                text: qsTr("View latest")
                onClicked: reportDialog.openFor(crashRow.newest.id, crashRow.newest)
            }
            IconButton {
                visible: crashRow.newest !== null
                iconName: "folder-open"
                tip: qsTr("Show the report files")
                onClicked: Diagnostics.open("crashes")
            }

            // The ones before it, a line each, so a crash that keeps coming back is seen as one.
            below: Column {
                visible: Diagnostics.crashes.length > 1
                width: parent.width
                spacing: 2

                Repeater {
                    model: Diagnostics.crashes.slice(1, 5)

                    Item {
                        id: earlier

                        required property var modelData

                        width: parent.width
                        height: 30

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - view.width - 12
                            text: qsTr("%1: %2").arg(Format.ago(earlier.modelData.when)).arg(earlier.modelData.cause)
                            role: "small"
                            color: Theme.textMuted
                        }
                        Button {
                            id: view
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            variant: "ghost"
                            size: "sm"
                            text: qsTr("View")
                            Accessible.name: qsTr("View the crash report from %1").arg(Format.ago(earlier.modelData.when))
                            onClicked: reportDialog.openFor(earlier.modelData.id, earlier.modelData)
                        }
                    }
                }
            }
        }

        SettingRow {
            label: qsTr("Problem report")
            description: App.discordUrl.length > 0
                         ? qsTr("One zip with Portal's logs and crash reports of the last five sessions, with names and sign-in taken out. It is saved to Downloads and nothing is sent: attach it to a bug report or to your question in Portal's Discord.")
                         : qsTr("One zip with Portal's logs and crash reports of the last five sessions, with names and sign-in taken out. It is saved to Downloads and nothing is sent: attach it wherever you ask for help.")
            keywords: "problem report zip diagnostics support help attach send logs crashes export discord"
            iconName: "archive"

            notes: Label {
                visible: pane.savedReport.length > 0
                width: parent.width
                text: qsTr("Saved: %1").arg(pane.savedReport.split(/[\\/]/).pop())
                role: "small"
                color: Theme.positive
                wrapMode: Text.WrapAnywhere
                elide: Text.ElideNone
            }

            Button {
                visible: pane.savedReport.length > 0
                variant: "ghost"
                text: qsTr("Show")
                onClicked: Diagnostics.reveal(pane.savedReport)
            }
            Button {
                objectName: "saveProblemReport"
                iconName: "download"
                text: qsTr("Save report")
                busy: Diagnostics.saving
                enabled: !Diagnostics.saving
                onClicked: Diagnostics.saveReport()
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
                searchName: qsTr("Website, help, Discord and bug reports")
                description: pane.linkNames[modelData.key].detail
                keywords: "link website help support " + pane.linkNames[modelData.key].words + " " + modelData.url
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

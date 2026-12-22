import QtQuick
import Portal

// What an export page says about files that may hold something private: that it is looking, that
// there is nothing, or which ones there are, each with why and a tick to include it all the same.
Column {
    id: group

    // The backend's ExportSecrets.
    property var secrets: null
    // An export was held because something turned up that was not shown here before.
    property bool asking: false

    readonly property string phase: secrets ? secrets.state : ""
    readonly property int found: secrets ? secrets.count : 0
    // A long list starts with its first few.
    readonly property int firstFew: 6
    property bool all: false

    // The names of a few files, and how many more there are.
    function names(paths) {
        const few = paths.slice(0, 3).join(", ")
        return paths.length > 3 ? qsTr("%1 and %n more", "", paths.length - 3).arg(few) : few
    }

    visible: phase.length > 0
    spacing: 10

    onPhaseChanged: {
        if (phase === "")
            all = false
        else if (phase === "found")
            rows.Accessible.announce(qsTr("%n file(s) may hold something private and stay on this PC", "", found))
    }

    SettingsNote {
        objectName: "exportPrivateLooking"
        visible: group.phase === "looking"
        busy: true
        text: qsTr("Looking for passwords, keys and sign-ins")
        actionText: qsTr("Stop")
        actionName: "exportPrivateStop"
        onTriggered: group.secrets.stop()
    }
    SettingsNote {
        objectName: "exportPrivateClear"
        visible: group.phase === "clear"
        tone: "good"
        text: qsTr("Nothing private found")
    }
    SettingsNote {
        objectName: "exportPrivateStopped"
        visible: group.phase === "cancelled"
        text: qsTr("Not looked through for passwords and keys yet. That happens before the file is written.")
        actionText: qsTr("Look now")
        actionName: "exportPrivateAgain"
        onTriggered: group.secrets.again()
    }
    SettingsNote {
        objectName: "exportPrivateFailed"
        visible: group.phase === "failed"
        tone: "warning"
        text: qsTr("The files could not be looked through. Is the drive they are on connected?")
        actionText: qsTr("Try again")
        onTriggered: group.secrets.again()
    }

    Column {
        visible: group.found > 0
        width: parent.width
        spacing: 8

        Column {
            width: parent.width
            spacing: 3

            Label {
                width: parent.width
                text: qsTr("These may hold something private")
                role: "strong"
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Label {
                width: parent.width
                text: group.asking ? qsTr("Nothing was written yet. They stay on this PC unless you include them. Export again when you have looked.")
                                   : qsTr("They stay on this PC unless you include them.")
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
        }

        Rectangle {
            width: parent.width
            height: rows.height + 16
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: Theme.line

            Column {
                id: rows
                objectName: "exportPrivateList"
                x: 12
                y: 8
                width: parent.width - 24

                Accessible.role: Accessible.List
                Accessible.name: qsTr("Files that may hold something private")

                Repeater {
                    model: group.secrets

                    Item {
                        id: entry

                        required property int index
                        required property string path
                        required property string why
                        required property bool needed
                        required property bool included

                        readonly property string reason: needed ? qsTr("%1. The pack may need this file to work.").arg(why) : why

                        visible: group.all || index < group.firstFew
                        width: rows.width
                        height: visible ? Math.max(words.height, tick.height) + 14 : 0

                        Accessible.role: Accessible.ListItem
                        Accessible.name: path
                        Accessible.description: reason

                        Rectangle {
                            visible: entry.index > 0
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }
                        Column {
                            id: words
                            y: 7
                            width: parent.width - tick.width - 16
                            spacing: 2

                            Label {
                                id: name
                                width: parent.width
                                text: entry.path
                                elide: Text.ElideMiddle

                                HoverHandler {
                                    id: over
                                }
                                Tip {
                                    text: name.truncated ? entry.path : ""
                                    shown: over.hovered
                                }
                            }
                            Label {
                                width: parent.width
                                text: entry.reason
                                role: "small"
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                        }
                        CheckBox {
                            id: tick
                            objectName: "exportInclude-" + entry.index
                            anchors.right: parent.right
                            y: 5
                            enabled: group.enabled
                            text: qsTr("Include anyway")
                            Accessible.name: qsTr("Include %1 anyway").arg(entry.path)
                            Accessible.description: entry.reason
                            onToggled: group.secrets.setIncluded(entry.index, checked)

                            Binding {
                                target: tick
                                property: "checked"
                                value: entry.included
                            }
                        }
                    }
                }
            }
        }
        SettingsLink {
            objectName: "exportPrivateAll"
            visible: group.found > group.firstFew
            text: group.all ? qsTr("Show fewer") : qsTr("Show all %1").arg(group.found)
            trailingIconName: group.all ? "chevron-up" : "chevron-down"
            onClicked: group.all = !group.all
        }
    }

    SettingsNote {
        visible: group.secrets !== null && group.phase !== "looking" && group.secrets.notLookedInto.length > 0
        text: visible ? qsTr("Too big to look through: %1. Leave them out if you are not sure what is in them.").arg(group.names(group.secrets.notLookedInto)) : ""
    }
    SettingsNote {
        visible: group.secrets !== null && group.secrets.serversLeftOut
        iconName: "eye-off"
        text: qsTr("Servers you keep private stay out")
    }
}

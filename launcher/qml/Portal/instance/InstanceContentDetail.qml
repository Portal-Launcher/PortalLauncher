import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// What opens under a row of the content list: what the file is in full, what
// is wrong with it and what to do about that, the update that is waiting and
// what it changes, the mods it needs and the ones that need it, and the plain
// facts about the file. Every part is left out when the launcher has nothing to say.
Item {
    id: panel

    property var item: null
    property var content: null
    property color tint: Theme.accentText

    signal jumpRequested(string fileId)
    signal updateRequested()
    signal versionRequested()
    signal switched(bool on)
    signal removeRequested()

    readonly property bool wide: width > 700
    readonly property real factsWidth: wide ? 300 : width - 32
    readonly property real mainWidth: wide ? width - factsWidth - 32 - 28 : width - 32
    readonly property bool isMod: item !== null && item.kind === "mod"
    // Asked for again whenever the mod's ties change.
    readonly property var needs: item && content && item.needsCount >= 0 ? content.related(item, "needs") : []
    readonly property var neededBy: item && content && item.neededByCount >= 0 ? content.related(item, "neededBy") : []
    readonly property string look: item ? item.state : "on"

    implicitHeight: Math.max(main.height, wide ? facts.height : 0) + (wide ? 0 : facts.height + 16) + 32

    component Fact: Row {
        id: fact

        property string label
        property string value
        property bool mono: false
        default property alias extra: tail.data

        visible: value.length > 0
        width: parent ? parent.width : 0
        spacing: 10

        Label {
            width: 64
            text: fact.label
            role: "small"
            color: Theme.textDim
        }
        Label {
            width: Math.min(implicitWidth, fact.width - 74 - tail.width - (tail.width > 0 ? 10 : 0))
            text: fact.value
            role: fact.mono ? "meta" : "small"
            font.capitalization: Font.MixedCase
            color: Theme.text
            elide: Text.ElideMiddle
        }
        Row {
            id: tail
            spacing: 6
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    component Link: Text {
        id: link

        property string iconName: ""
        signal clicked()

        text: ""
        color: tap.pressed ? Theme.text : spot.hovered ? Theme.text : Theme.textMuted
        font.family: Theme.fontUi
        font.pixelSize: 12
        font.weight: Font.Medium
        font.underline: spot.hovered
        textFormat: Text.PlainText

        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: link.clicked()

        HoverHandler {
            id: spot
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            id: tap
            onTapped: link.clicked()
        }
    }

    component ModChip: Rectangle {
        id: chip

        property string text
        property bool on: true
        signal clicked()

        implicitWidth: Math.min(220, chipLabel.implicitWidth + 18)
        implicitHeight: 24
        radius: 6
        color: chipTap.pressed ? Theme.pressed : chipSpot.hovered ? Theme.hover : Theme.raised
        border.width: 1
        border.color: Theme.line

        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: chip.clicked()

        Label {
            id: chipLabel
            anchors.centerIn: parent
            width: Math.min(implicitWidth, 202)
            text: chip.text
            role: "small"
            color: chip.on ? Theme.text : Theme.textDim
        }
        HoverHandler {
            id: chipSpot
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            id: chipTap
            onTapped: chip.clicked()
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.bottomMargin: 2
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: Theme.line
    }
    // The panel is not part of the row: a click on it does not close it.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    Column {
        id: main
        x: 16
        y: 16
        width: panel.mainWidth
        spacing: 14

        Label {
            visible: text.length > 0
            width: parent.width
            text: panel.item ? panel.item.description : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 4
            lineHeight: 1.3
            color: Theme.textMuted
        }

        // What is wrong, and the one thing that would put it right.
        Rectangle {
            visible: panel.look === "broken" || panel.look === "duplicate" || panel.look === "warning"
            width: parent.width
            height: troubleRow.height + 20
            radius: Theme.radius
            color: Theme.alpha(panel.look === "warning" ? Theme.warning : Theme.danger, Theme.dark ? 0.1 : 0.08)

            Row {
                id: troubleRow
                x: 12
                y: 10
                width: parent.width - 24
                spacing: 10

                Icon {
                    name: "triangle-alert"
                    size: 15
                    color: panel.look === "warning" ? Theme.warning : Theme.danger
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    width: parent.width - 25 - (fix.visible ? fix.width + 10 : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    text: {
                        const it = panel.item
                        if (!it)
                            return ""
                        const parts = []
                        if (it.troubleText.length > 0)
                            parts.push(it.troubleText)
                        if (it.issue.length > 0)
                            parts.push(it.issue)
                        return parts.join(" ")
                    }
                }
                Button {
                    id: fix
                    objectName: "contentFix"
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    visible: panel.item !== null && (panel.item.trouble === "needsOff" || panel.item.trouble === "duplicate" || panel.look === "broken")
                    text: panel.item && panel.item.trouble === "needsOff" ? qsTr("Turn it on") : panel.item && panel.item.trouble === "empty" ? qsTr("Remove it") : qsTr("Turn this one off")
                    onClicked: {
                        if (panel.item.trouble === "empty") {
                            panel.removeRequested()
                        } else if (panel.item.trouble === "needsOff") {
                            const off = panel.needs.filter(n => !n.enabled).map(n => panel.content.byId(n.fileId))
                            panel.content.setEnabled(off, true)
                        } else {
                            panel.switched(false)
                        }
                    }
                }
            }
        }

        // The update that is waiting: from what to what, and what its author says changed.
        Rectangle {
            visible: panel.item !== null && panel.item.updateVersion.length > 0
            width: parent.width
            height: updateColumn.height + 24
            radius: Theme.radius
            color: Theme.alpha(panel.tint, Theme.dark ? 0.1 : 0.08)

            Column {
                id: updateColumn
                x: 12
                y: 12
                width: parent.width - 24
                spacing: 8

                Item {
                    width: parent.width
                    height: 28

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Label {
                            text: panel.item && panel.item.pinned ? qsTr("A newer version is held back") : qsTr("Update available")
                            role: "strong"
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            width: Math.min(implicitWidth, 150)
                            text: panel.item ? panel.item.version : ""
                            role: "meta"
                            font.capitalization: Font.MixedCase
                            color: Theme.textMuted
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Icon {
                            name: "arrow-right"
                            size: 12
                            color: Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            width: Math.min(implicitWidth, Math.max(80, updateColumn.width - 330))
                            text: panel.item ? panel.item.updateVersion : ""
                            role: "meta"
                            font.capitalization: Font.MixedCase
                            color: panel.tint
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                    Button {
                        objectName: "detailUpdate"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "primary"
                        iconName: "arrow-up"
                        busy: panel.item !== null && panel.item.updating
                        enabled: panel.item !== null && panel.item.hasUpdate && !panel.item.updating
                        text: panel.item && panel.item.pinned ? qsTr("Pinned") : qsTr("Update")
                        onClicked: panel.updateRequested()
                    }
                }
                Label {
                    visible: text.length > 0
                    width: parent.width
                    text: panel.item ? panel.item.changelog : ""
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    maximumLineCount: 9
                    lineHeight: 1.3
                }
                Label {
                    visible: panel.item !== null && panel.item.changelog.length === 0
                    width: parent.width
                    text: qsTr("Its author did not write down what changed.")
                    role: "small"
                    color: Theme.textDim
                }
            }
        }

        // Resource packs: where it stands in the game's own list.
        Row {
            visible: panel.item !== null && panel.item.kind === "resourcepack" && panel.content !== null && panel.content.orderKnown && panel.item.enabled
            spacing: 8

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: panel.item && panel.item.inUse ? qsTr("Selected in the game. Packs higher in its list win where two change the same thing.")
                                                   : qsTr("In the folder, but not selected in the game.")
                role: "small"
                color: Theme.textMuted
                width: Math.min(implicitWidth, main.width - packActions.width - 8)
                wrapMode: Text.WordWrap
            }
            Row {
                id: packActions
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Button {
                    objectName: "packUse"
                    size: "sm"
                    text: panel.item && panel.item.inUse ? qsTr("Take out") : qsTr("Select")
                    onClicked: panel.content.setInUse(panel.item, !panel.item.inUse)
                }
                IconButton {
                    visible: panel.item !== null && panel.item.inUse
                    extent: 28
                    iconName: "arrow-up"
                    tip: qsTr("Move up: wins over the packs below")
                    onClicked: panel.content.moveInOrder(panel.item, panel.item.order + 1)
                }
                IconButton {
                    visible: panel.item !== null && panel.item.inUse
                    extent: 28
                    iconName: "arrow-down"
                    tip: qsTr("Move down")
                    enabled: panel.item !== null && panel.item.order > 0
                    onClicked: panel.content.moveInOrder(panel.item, panel.item.order - 1)
                }
            }
        }

        Column {
            visible: panel.needs.length > 0 || (panel.item !== null && panel.item.elsewhere.length > 0)
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Needs")
                role: "caption"
                color: Theme.textDim
            }
            Flow {
                width: parent.width
                spacing: 6

                Repeater {
                    model: panel.needs

                    ModChip {
                        required property var modelData
                        text: modelData.enabled ? modelData.name : qsTr("%1 (off)").arg(modelData.name)
                        on: modelData.enabled
                        onClicked: panel.jumpRequested(modelData.fileId)
                    }
                }
            }
            Label {
                visible: panel.item !== null && panel.item.elsewhere.length > 0
                width: parent.width
                text: panel.item ? qsTr("Also asks for %1. No file here goes by that name; mods often carry such parts inside themselves.").arg(panel.item.elsewhere.join(", ")) : ""
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
        }

        Column {
            visible: panel.neededBy.length > 0
            width: parent.width
            spacing: 6

            Label {
                text: Format.count(panel.neededBy.length, qsTr("Needed by 1 mod"), qsTr("Needed by %1 mods"))
                role: "caption"
                color: Theme.textDim
            }
            Flow {
                width: parent.width
                spacing: 6

                Repeater {
                    // A library can be needed by hundreds; the first dozen show who.
                    model: panel.neededBy.slice(0, 12)

                    ModChip {
                        required property var modelData
                        text: modelData.name
                        on: modelData.enabled
                        onClicked: panel.jumpRequested(modelData.fileId)
                    }
                }
                Label {
                    visible: panel.neededBy.length > 12
                    height: 24
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("and %1 more").arg(panel.neededBy.length - 12)
                    role: "small"
                    color: Theme.textDim
                }
            }
        }

        Row {
            spacing: 16

            Link {
                visible: panel.item !== null && panel.item.homepage.length > 0
                text: panel.item && panel.item.source === "modrinth" ? qsTr("Modrinth page") : panel.item && panel.item.source === "curseforge" ? qsTr("CurseForge page") : qsTr("Project page")
                onClicked: Discover.openInstalled(panel.content && panel.content.instance ? panel.content.instance.instanceId : "", panel.item.fileName, panel.item.homepage)
            }
            Link {
                visible: panel.item !== null && panel.item.website.length > 0 && panel.item.website !== panel.item.homepage
                text: qsTr("Website")
                onClicked: App.openExternal(panel.item.website)
            }
            Link {
                visible: panel.item !== null && panel.item.issuesPage.length > 0
                text: qsTr("Report a problem")
                onClicked: App.openExternal(panel.item.issuesPage)
            }
            Link {
                text: qsTr("Show in folder")
                onClicked: panel.content.reveal(panel.item)
            }
        }
    }

    Column {
        id: facts
        x: panel.wide ? panel.width - panel.factsWidth - 16 : 16
        y: panel.wide ? 16 : main.y + main.height + 16
        width: panel.factsWidth
        spacing: 9

        Fact {
            label: qsTr("Version")
            value: panel.item ? panel.item.version : ""
            mono: true

            Icon {
                visible: panel.item !== null && panel.item.pinned
                name: "pin"
                size: 12
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Link {
                objectName: "detailVersions"
                visible: panel.item !== null && panel.item.source.length > 0
                text: panel.item && panel.item.pinned ? qsTr("Change or unpin") : qsTr("Change or pin")
                onClicked: panel.versionRequested()
            }
        }
        Fact {
            label: qsTr("Updated")
            value: panel.item && panel.item.lastUpdated > 0 ? (panel.item.previousVersion.length > 0 ? qsTr("%1, from %2").arg(Format.ago(panel.item.lastUpdated)).arg(panel.item.previousVersion) : Format.ago(panel.item.lastUpdated)) : ""

            Link {
                visible: panel.item !== null && panel.item.previousVersion.length > 0
                text: qsTr("Undo")
                onClicked: panel.content.rollback(panel.item)
            }
        }
        Fact {
            label: qsTr("Added")
            value: panel.item && panel.item.added > 0 ? Qt.locale().toString(new Date(panel.item.added), "d MMM yyyy") : ""
        }
        Fact {
            label: qsTr("From")
            value: {
                const it = panel.item
                if (!it)
                    return ""
                const site = it.source === "modrinth" ? "Modrinth" : it.source === "curseforge" ? "CurseForge" : qsTr("A file added by hand")
                return it.origin === "pack" ? (it.userUpdated ? qsTr("%1, with the pack, updated by you").arg(site) : qsTr("%1, with the pack").arg(site)) : it.origin === "added" ? qsTr("%1, added by you").arg(site) : site
            }
        }
        Fact {
            label: qsTr("By")
            value: panel.item ? panel.item.author : ""
        }
        Fact {
            label: qsTr("Made for")
            value: panel.item ? panel.item.madeFor : ""
        }
        Fact {
            label: qsTr("Runs on")
            value: panel.item && panel.item.side === "client" ? qsTr("Your side only") : panel.item && panel.item.side === "server" ? qsTr("The server only") : ""
        }
        Fact {
            label: qsTr("License")
            value: panel.item ? panel.item.license : ""
        }
        Fact {
            label: qsTr("File")
            value: panel.item ? panel.item.fileName : ""
        }
        Fact {
            label: qsTr("Size")
            value: panel.item ? InstanceWords.bytes(panel.item.size) : ""
        }
        Fact {
            label: qsTr("Tag")
            value: panel.item ? panel.item.group : ""
        }
    }
}

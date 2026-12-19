import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// Step one: exactly what friends will get, in plain words, before anything
// leaves this computer. The owner can mark mods as optional here.
Item {
    id: step

    property var manifest: null

    signal cancelled()
    signal confirmed()

    readonly property bool hasMods: manifest !== null && manifest.modCount > 0
    // The instance is being read, or Modrinth could not be asked: nothing to confirm yet.
    readonly property bool reading: manifest !== null && manifest.loading
    readonly property bool broken: manifest !== null && !manifest.loading && manifest.error.length > 0
    readonly property bool ready: manifest !== null && !reading && !broken
    readonly property real cellWidth: Math.floor((width - 10) / 2)

    component Fact: Item {
        id: fact

        property string iconName
        property string title
        property string detail
        property color tone: Theme.accentText
        default property alias extra: slot.data

        height: 50

        Rectangle {
            id: tile
            y: 2
            width: 32
            height: 32
            radius: 8
            color: Theme.raised
            border.width: 1
            border.color: Theme.line

            Icon {
                anchors.centerIn: parent
                name: fact.iconName
                size: 15
                color: fact.tone
            }
        }
        Label {
            x: 44
            y: 0
            width: parent.width - 44 - slot.width - 8
            text: fact.title
            role: "strong"
            font.weight: Font.DemiBold
        }
        Label {
            x: 44
            y: 19
            width: parent.width - 44 - slot.width - 8
            text: fact.detail
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            lineHeight: 1.15
        }
        Item {
            id: slot
            anchors.right: parent.right
            y: 6
            width: childrenRect.width
            height: childrenRect.height
        }
    }

    // Summary
    Flow {
        id: summary
        width: parent.width
        spacing: 10

        Fact {
            width: step.cellWidth
            iconName: "link"
            title: !step.manifest ? "" : step.reading ? qsTr("Reading the instance") : step.broken ? qsTr("Could not ask Modrinth") : step.hasMods ? qsTr("%1 of %2 mods come from Modrinth").arg(step.manifest.modrinthCount).arg(step.manifest.modCount) : qsTr("No mods in this instance")
            detail: !step.manifest ? "" : step.reading ? qsTr("Checking every mod against Modrinth. Nothing is uploaded yet.") : step.broken ? qsTr("Without that, the launcher cannot tell which mods need uploading.") : step.hasMods ? qsTr("Friends download those from Modrinth. They are not uploaded.") : qsTr("Friends get Minecraft %1 set up the way you have it.").arg(step.manifest.instance.mcVersion)
        }
        // Says nothing about uploads until the mods have been checked: before that a 0 here
        // would claim everything is on Modrinth when nothing has been asked yet.
        Fact {
            width: step.cellWidth
            visible: step.manifest !== null && !step.reading
            iconName: "upload"
            title: !step.manifest ? "" : Format.count(step.manifest.uploadCount, qsTr("1 other file is uploaded"), qsTr("%1 other files are uploaded"))
            detail: !step.manifest ? "" : step.manifest.uploadCount === 0 ? qsTr("Everything in this instance is on Modrinth.") : qsTr("%1 in total: files that are not on Modrinth.").arg(Social.bytes(step.manifest.uploadBytes))
        }
        Fact {
            width: step.cellWidth
            visible: step.manifest !== null && step.manifest.disabledCount > 0
            iconName: "eye-off"
            tone: Theme.textMuted
            title: !step.manifest ? "" : Format.count(step.manifest.disabledCount, qsTr("1 disabled mod is left out"), qsTr("%1 disabled mods are left out"))
            detail: qsTr("Turn a mod on in the instance if friends should get it.")
        }
        Fact {
            width: step.cellWidth
            visible: step.manifest !== null && step.manifest.packCount > 0 && step.manifest.canShrink
            iconName: "shrink"
            tone: step.manifest && step.manifest.shrinkPacks ? Theme.accentText : Theme.textMuted
            title: !step.manifest ? "" : step.manifest.shrinkPacks ? qsTr("Resource packs are shrunk first") : qsTr("Resource packs are sent as they are")
            detail: !step.manifest ? "" : step.manifest.shrinkPacks ? qsTr("%1 before shrinking. They look the same in game.").arg(Social.bytes(step.manifest.packBytes)) : qsTr("%1 as they are.").arg(Social.bytes(step.manifest.packBytes))

            Switch {
                objectName: "shrinkSwitch"
                quiet: true
                checked: step.manifest !== null && step.manifest.shrinkPacks
                onToggled: step.manifest.shrinkPacks = checked
                Accessible.name: qsTr("Shrink resource packs before upload")
            }
        }
        Fact {
            width: step.cellWidth
            visible: step.manifest !== null && step.manifest.configCount > 0
            iconName: "file-cog"
            tone: step.manifest && step.manifest.includeConfigs ? Theme.accentText : Theme.textMuted
            title: !step.manifest ? "" : step.manifest.includeConfigs ? Format.count(step.manifest.configCount, qsTr("1 config file is shared"), qsTr("%1 config files are shared")) : qsTr("Config files stay on this PC")
            detail: !step.manifest ? "" : step.manifest.includeConfigs ? qsTr("Friends get your mod settings, and yours replace theirs on every update.") : qsTr("Friends keep their own mod settings.")

            Switch {
                objectName: "configSwitch"
                quiet: true
                checked: step.manifest !== null && step.manifest.includeConfigs
                onToggled: step.manifest.includeConfigs = checked
                Accessible.name: qsTr("Share config files")
            }
        }
    }

    // List tools
    Item {
        id: tools
        anchors.top: summary.bottom
        anchors.topMargin: 14
        width: parent.width
        height: Theme.controlHeightSm

        Row {
            spacing: 8
            anchors.verticalCenter: parent.verticalCenter

            Chip {
                objectName: "shareFilterMods"
                text: qsTr("Mods")
                count: step.manifest ? step.manifest.modCount : 0
                checked: step.manifest !== null && step.manifest.filter === "mods"
                onClicked: step.manifest.filter = "mods"
            }
            Chip {
                objectName: "shareFilterUploads"
                text: qsTr("Uploaded")
                iconName: "upload"
                count: step.manifest ? step.manifest.uploadCount : 0
                checked: step.manifest !== null && step.manifest.filter === "uploads"
                onClicked: step.manifest.filter = "uploads"
            }
            Chip {
                objectName: "shareFilterLeft"
                visible: step.manifest !== null && step.manifest.disabledCount + step.manifest.blockedCount > 0
                text: qsTr("Left out")
                iconName: step.manifest && step.manifest.blockedCount > 0 ? "triangle-alert" : "eye-off"
                count: step.manifest ? step.manifest.disabledCount + step.manifest.blockedCount : 0
                checked: step.manifest !== null && step.manifest.filter === "left"
                onClicked: step.manifest.filter = "left"
            }
        }

        SearchField {
            id: search
            objectName: "shareSearch"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(220, parent.width * 0.32)
            height: Theme.controlHeightSm
            placeholderText: qsTr("Find")
            onTextChanged: if (step.manifest) step.manifest.search = text
        }
    }

    Item {
        id: caption
        anchors.top: tools.bottom
        anchors.topMargin: 10
        width: parent.width
        height: 16

        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 90
            text: !step.manifest ? "" : step.manifest.filter === "mods" ? qsTr("Mark a mod optional and each friend decides whether to use it.")
                : step.manifest.filter === "uploads" ? qsTr("These files are sent as they are. Friends are asked before files like these are added later.")
                : qsTr("These stay on your computer.")
            role: "small"
            color: Theme.textDim
        }
        Label {
            visible: step.manifest !== null && step.manifest.filter === "mods"
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Optional")
            role: "meta"
            color: Theme.textDim
        }
    }

    // As tall as a whole number of rows fits, so the list never rests with a
    // row cut off at the bottom.
    Rectangle {
        id: frame

        readonly property real rowHeight: step.manifest !== null && step.manifest.filter === "left" ? 54 : 40
        readonly property real chrome: 10
        readonly property real room: footer.y - 16 - y

        y: caption.y + caption.height + 8
        width: parent.width
        height: Math.max(rowHeight * 3 + chrome, Math.floor((room - chrome) / rowHeight) * rowHeight + chrome)
        radius: Theme.radiusLg
        color: Theme.window
        border.width: 1
        border.color: Theme.line

        ListView {
            id: list
            objectName: "shareList"
            anchors.fill: parent
            anchors.margins: 5
            clip: true
            model: step.manifest ? step.manifest.rows : null
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            // The switches in the rows take the keyboard; Up and Down go from one to the next, not to the list.
            keyNavigationEnabled: false

            SmoothWheel {
                id: wheel
                flickable: list
                step: frame.rowHeight * 2
            }

            ScrollGuard {
                flickable: list
                rowHeight: frame.rowHeight
                wheel: wheel
            }

            ScrollBar.vertical: ScrollBar {
                persistent: true
            }

            delegate: Item {
                id: row

                required property int index
                required property string itemId
                required property string name
                required property string version
                required property string kind
                required property string source
                required property double size
                required property bool optional
                required property string reason

                readonly property bool leftOut: source === "blocked" || source === "disabled"

                width: list.width
                height: leftOut ? 54 : 40

                Accessible.role: Accessible.ListItem
                Accessible.name: name

                HoverHandler {
                    id: rowHover
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: 4
                    anchors.rightMargin: 12
                    radius: Theme.radiusSm
                    color: rowHover.hovered || Pad.within(row) ? Theme.surface : "transparent"
                }

                // Mods have no icon here, so each gets a pixel glyph made from its name.
                PixelGlyph {
                    visible: row.kind === "mod" && !row.leftOut
                    x: 12
                    y: 7
                    width: 26
                    height: 26
                    cornerRadius: 6
                    name: row.name
                }
                Rectangle {
                    visible: row.kind !== "mod" || row.leftOut
                    x: 12
                    y: row.leftOut ? 9 : 7
                    width: 26
                    height: 26
                    radius: 6
                    color: row.source === "blocked" ? Theme.alpha(Theme.warning, 0.14) : Theme.raised

                    Icon {
                        anchors.centerIn: parent
                        name: row.source === "blocked" ? "triangle-alert" : row.source === "disabled" ? "eye-off" : row.kind === "resourcepack" ? "image" : "file-cog"
                        size: 13
                        color: row.source === "blocked" ? Theme.warning : Theme.textDim
                    }
                }

                Label {
                    id: nameLabel
                    x: 50
                    y: row.leftOut ? 8 : 0
                    height: row.leftOut ? implicitHeight : parent.height
                    verticalAlignment: Text.AlignVCenter
                    width: Math.min(implicitWidth, parent.width - 50 - 230)
                    text: row.name
                    role: "strong"
                    color: row.source === "disabled" ? Theme.textMuted : Theme.text
                }
                Label {
                    anchors.left: nameLabel.right
                    anchors.leftMargin: 9
                    anchors.baseline: nameLabel.baseline
                    visible: !row.leftOut || row.version.length > 0
                    text: row.version
                    role: "meta"
                    color: Theme.textDim
                }
                Label {
                    visible: row.leftOut
                    x: 50
                    y: 28
                    width: parent.width - 50 - 110
                    text: row.reason
                    role: "small"
                    color: row.source === "blocked" ? Theme.warning : Theme.textDim
                }

                // Where it comes from
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: row.kind === "mod" && !row.leftOut ? 76 : 24
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Icon {
                        visible: !row.leftOut
                        name: row.source === "modrinth" ? "link" : "upload"
                        size: 13
                        color: row.source === "modrinth" ? Theme.textDim : Theme.accentText
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: row.source === "modrinth" ? qsTr("Modrinth") : row.size > 0 ? Social.bytes(row.size) : ""
                        role: "small"
                        tabular: true
                        color: row.source === "upload" ? Theme.text : Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                Switch {
                    visible: row.kind === "mod" && !row.leftOut
                    quiet: true
                    anchors.right: parent.right
                    anchors.rightMargin: 24
                    anchors.verticalCenter: parent.verticalCenter
                    checked: row.optional
                    onToggled: step.manifest.setOptional(row.itemId, checked)
                    Accessible.name: qsTr("%1 is optional").arg(row.name)
                }
            }
        }

        Label {
            anchors.centerIn: parent
            visible: step.ready && step.manifest.matchCount === 0
            text: search.text.length > 0 ? qsTr("Nothing matches \"%1\"").arg(search.text) : qsTr("Nothing here")
            color: Theme.textDim
        }
        Row {
            anchors.centerIn: parent
            visible: step.reading
            spacing: 10

            Spinner {
                size: 16
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: qsTr("Reading mods and checking them against Modrinth")
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Column {
            anchors.centerIn: parent
            visible: step.broken
            width: Math.min(parent.width - 48, 420)
            spacing: 10

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: step.manifest ? step.manifest.error : ""
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Button {
                objectName: "shareReviewRetry"
                anchors.horizontalCenter: parent.horizontalCenter
                iconName: "rotate-cw"
                text: qsTr("Try again")
                onClicked: step.manifest.reload()
            }
        }
    }

    // Footer
    Item {
        id: footer
        anchors.bottom: parent.bottom
        width: parent.width
        height: Theme.controlHeight

        Row {
            anchors.left: parent.left
            anchors.right: buttons.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Icon {
                visible: step.manifest !== null && step.manifest.blockedCount > 0
                name: "triangle-alert"
                size: 15
                color: Theme.warning
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: Math.min(implicitWidth, parent.width - 110)
                text: !step.manifest ? "" : step.manifest.blockedCount > 0 ? Format.count(step.manifest.blockedCount, qsTr("1 item cannot be shared."), qsTr("%1 items cannot be shared."))
                    : step.manifest.optionalCount > 0 ? Format.count(step.manifest.optionalCount, qsTr("1 mod is optional."), qsTr("%1 mods are optional."))
                    : qsTr("Nothing is uploaded until you continue.")
                role: "small"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Button {
                objectName: "shareSeeWhy"
                visible: step.manifest !== null && step.manifest.blockedCount > 0 && step.manifest.filter !== "left"
                size: "sm"
                variant: "ghost"
                text: qsTr("See why")
                onClicked: step.manifest.filter = "left"
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Row {
            id: buttons
            anchors.right: parent.right
            spacing: 8

            Button {
                text: qsTr("Cancel")
                onClicked: step.cancelled()
            }
            Button {
                objectName: "shareUploadButton"
                enabled: step.ready
                variant: "primary"
                iconName: "upload"
                text: !step.manifest ? "" : step.manifest.uploadBytes > 0 ? qsTr("Upload %1 and share").arg(Social.bytes(step.manifest.uploadBytes)) : qsTr("Share")
                onClicked: step.confirmed()
            }
        }
    }
}

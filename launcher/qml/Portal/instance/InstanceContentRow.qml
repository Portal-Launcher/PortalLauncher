import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords
import "../discover/reviews"
import "../discover/reviews/ReviewWords.js" as ReviewWords

// One mod, resource pack, shader pack or data pack in the content list: what
// it is, where it came from and whether it is on, with its details underneath
// when the row is open. Kept light: a row at rest is a picture, two lines of
// text and a switch; everything else is behind a Loader.
Item {
    id: row

    property var item: null              // InstanceContentItem
    property var content: null           // InstanceContent, for the details
    property var modSettings: null       // InstanceModSettings, for the details
    property bool selected: false
    property bool selecting: false       // something is selected, so checkboxes stay up
    property bool current: false         // keyboard cursor
    property bool menuOpen: false
    property bool compact: false
    property bool expanded: false
    // Which fact the right-hand column follows: "added", "updated", "size" or "" for none.
    property string metric: ""
    // Whether "added by you" is worth saying on this list (see the view).
    property bool showOrigin: false
    property color tint: Theme.accentText

    signal picked(int modifiers)
    signal toggled()
    signal menuRequested(real x, real y)
    signal updateRequested()
    signal switched(bool on)
    signal expandRequested()
    signal jumpRequested(string fileId)
    signal versionRequested()
    signal settingsRequested()
    signal removeRequested()
    signal detailsWalked(Item to)
    signal detailsLeft(bool down)

    readonly property int rowHeight: compact ? 34 : 64
    // The details while the row is open, for the list to walk the keyboard into.
    readonly property var details: detail.item
    readonly property bool hot: hover.hovered || menuOpen
    readonly property string look: item ? item.state : "on"
    readonly property bool off: look === "off"
    readonly property bool wrong: look === "broken" || look === "duplicate"
    readonly property bool wide: width > 860
    // The mark on the picture shows while picking, or while the pointer is over the picture.
    readonly property bool picking: row.selected || row.selecting || tileHover.hovered
    readonly property int tileSize: compact ? 22 : 44
    readonly property real textX: compact ? 44 : 70
    // "Stopped the game on Friday with 6.2", when a crash on this PC led to it. It says so while it is off, too: that is why.
    property string stopped: ""
    // What the second line says: what is wrong when something is, else what the file is.
    readonly property string note: {
        const it = row.item
        if (!it)
            return ""
        if (!row.off && it.troubleText.length > 0)
            return it.troubleText
        if (row.stopped.length > 0)
            return row.stopped
        if (it.issue.length > 0)
            return it.issue
        if (it.description.length > 0)
            return it.description
        return it.author.length > 0 ? qsTr("By %1").arg(it.author) : it.fileName
    }
    // Whether that line has to stand: it says what is wrong, or something about the file itself.
    readonly property bool telling: item !== null && (!row.off && item.troubleText.length > 0 || item.issue.length > 0 || row.stopped.length > 0)
    // Where it has not, a friend who recommends it has the line.
    readonly property string friendly: Reviews.thumbs && !row.telling && !row.off && !row.compact && item !== null && item.favoriteKey.length > 0 && Reviews.revision >= 0
                                       ? ReviewWords.friends(Reviews.friendsSay({ id: item.favoriteKey, type: item.kind === "shaderpack" ? "shader" : item.kind })) : ""
    readonly property color noteColor: row.off ? Theme.textDisabled : row.wrong ? Theme.danger : row.look === "warning" || row.stopped.length > 0 ? Theme.warning : Theme.textDim
    // How many other instances use the one stored copy of this file. Read again whenever the store says who uses what changed.
    readonly property int sharedWith: item && Storage.storeRevision >= 0 ? Storage.alsoIn(item.filePath) : 0
    readonly property string metricText: {
        const it = row.item
        if (!it || metric === "")
            return ""
        if (metric === "size")
            return InstanceWords.bytes(it.size)
        if (metric === "updated")
            return it.lastUpdated > 0 ? Format.ago(it.lastUpdated) : ""
        return it.added > 0 ? Format.ago(it.added) : ""
    }

    implicitHeight: rowHeight + (detail.item ? detail.item.implicitHeight + 10 : 0)

    Accessible.role: Accessible.ListItem
    Accessible.name: item ? item.name : ""
    Accessible.description: item ? (row.friendly.length > 0 ? row.friendly + ". " : row.note.length > 0 ? row.note + ". " : "") + qsTr("Version %1").arg(item.version) : ""
    Accessible.selected: selected

    // A small word beside a name. `lifted` is for a row that is hovered or open, so the mark stays a step above it.
    component Mark: Rectangle {
        id: mark

        property string text
        property string iconName: ""
        property color tone: Theme.textMuted
        property bool strong: false
        property bool lifted: false
        property string tip: ""

        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        implicitWidth: markRow.implicitWidth + 12
        implicitHeight: 18
        radius: 5
        color: strong ? Theme.alpha(tone, Theme.dark ? 0.16 : 0.12) : lifted ? Theme.hover : Theme.raised

        Row {
            id: markRow
            anchors.centerIn: parent
            spacing: 4

            Icon {
                visible: mark.iconName.length > 0
                name: mark.iconName
                size: 10
                color: mark.tone
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                visible: mark.text.length > 0
                text: mark.text
                role: "caption"
                color: mark.tone
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        HoverHandler {
            id: markHover
        }
        Tip {
            text: mark.tip
            shown: markHover.hovered && mark.tip.length > 0
        }
    }

    HoverHandler {
        id: hover
    }
    MouseArea {
        width: parent.width
        height: row.rowHeight
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        // As in the Library: Ctrl or Shift pick, a press on the picture picks, and while
        // something is picked a plain click adds or takes away. Otherwise a click opens the row.
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                row.menuRequested(mouse.x, mouse.y)
            else if (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))
                row.picked(mouse.modifiers)
            else if (row.selecting || (mouse.x >= tile.x - 6 && mouse.x <= tile.x + tile.width + 6))
                row.toggled()
            else
                row.expandRequested()
        }
    }
    Item {
        id: tileZone
        x: tile.x - 6
        width: tile.width + 12
        height: row.rowHeight

        HoverHandler {
            id: tileHover
        }
    }

    Rectangle {
        y: 1
        width: parent.width
        height: row.rowHeight - 2
        radius: Theme.radius
        color: row.selected ? Theme.alpha(row.tint, 0.16) : row.hot || row.expanded ? Theme.raised : "transparent"
        border.width: row.current ? 1 : 0
        border.color: Theme.alpha(row.tint, 0.5)
    }

    // The picture always stays; being picked is a mark on its corner, never in its place.
    Rectangle {
        id: tile
        x: 12
        y: Math.round((row.rowHeight - height) / 2)
        width: row.tileSize
        height: row.tileSize
        radius: row.compact ? 6 : 10
        color: Theme.raised
        opacity: row.off ? 0.45 : 1

        Loader {
            anchors.fill: parent
            active: row.item !== null && (!art.item || !art.item.ready)
            sourceComponent: Icon {
                name: row.item && row.item.kind === "mod" ? "puzzle" : row.item && row.item.kind === "shaderpack" ? "sun" : row.item && row.item.kind === "datapack" ? "braces" : "brush"
                size: row.compact ? 13 : 18
                color: Theme.textDim
            }
        }
        Loader {
            id: art
            anchors.fill: parent
            active: row.item !== null && String(row.item.icon).length > 0
            sourceComponent: Cover {
                radius: tile.radius
                source: row.item ? row.item.icon : ""
                decodeSize: Qt.size(96, 96)
                placeholder: "transparent"
            }
        }
    }
    Rectangle {
        visible: row.picking
        x: tile.x - 5
        y: tile.y - 5
        width: row.compact ? 14 : 16
        height: width
        radius: 5
        color: row.selected ? Theme.accent : Theme.window
        border.width: row.selected ? 0 : 1.5
        border.color: tileHover.hovered ? Theme.textMuted : Theme.lineStrong

        Icon {
            anchors.centerIn: parent
            visible: row.selected
            name: "check"
            size: row.compact ? 10 : 11
            color: Theme.accentInk
        }
    }

    // Name, and beside it the few things worth a mark: who made it, what is wrong, what is unusual.
    Row {
        id: head
        x: row.textX
        y: row.compact ? Math.round((row.rowHeight - height) / 2) : 11
        width: row.width - x - cluster.width - 26
        height: 20
        spacing: 8

        Label {
            id: nameLabel
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, Math.max(60, head.width - marks.width - (byline.visible ? Math.min(byline.implicitWidth, 150) + 8 : 0) - 8))
            text: row.item ? row.item.name : ""
            role: row.compact ? "strong" : "title"
            color: row.off ? Theme.textDim : Theme.text
        }
        Label {
            id: byline
            anchors.verticalCenter: parent.verticalCenter
            visible: !row.compact && row.wide && row.item !== null && row.item.author.length > 0 && row.item.description.length > 0
            width: Math.min(implicitWidth, 150)
            text: row.item ? row.item.author : ""
            role: "small"
            color: row.off ? Theme.textDisabled : Theme.textDim
        }
        Loader {
            id: marks
            anchors.verticalCenter: parent.verticalCenter
            active: row.item !== null && (row.look === "broken" || row.look === "duplicate" || row.look === "warning" || row.item.pinned || (row.showOrigin && row.item.origin === "added")
                                          || row.item.side.length > 0 || row.item.channel.length > 0 || row.item.inUse || row.item.neededByCount > 0
                                          || (row.sharedWith > 0 && row.wide && !row.compact))
            visible: active
            width: active && item ? item.implicitWidth : 0
            sourceComponent: Row {
                spacing: 6

                Mark {
                    visible: row.look === "broken" || row.look === "duplicate" || row.look === "warning"
                    strong: true
                    iconName: "triangle-alert"
                    tone: row.look === "warning" ? Theme.warning : Theme.danger
                    text: row.look === "broken" ? (row.item && row.item.trouble === "empty" ? qsTr("Empty file") : qsTr("Cannot run here")) : row.look === "duplicate" ? qsTr("On twice")
                        : row.item && row.item.trouble === "needsOff" ? qsTr("Missing a mod it needs") : qsTr("Other game version")
                }
                Mark {
                    visible: row.item !== null && row.item.inUse
                    strong: true
                    tone: Theme.positive
                    iconName: "check"
                    text: row.item && row.item.kind === "shaderpack" ? qsTr("In use") : row.item && row.item.order >= 0 && row.compact === false ? qsTr("Selected in game") : qsTr("Selected")
                }
                Mark {
                    visible: row.item !== null && row.item.origin === "pack" && row.item.userUpdated
                    lifted: row.hot || row.expanded
                    iconName: "refresh-cw"
                    text: row.compact ? "" : qsTr("Updated by you")
                    tip: qsTr("Included with the pack; you changed its version")
                }
                Mark {
                    visible: row.showOrigin && row.item !== null && row.item.origin === "added"
                    lifted: row.hot || row.expanded
                    iconName: "user-plus"
                    text: row.compact ? "" : qsTr("Added by you")
                    tip: qsTr("Not part of the pack this instance was made from")
                }
                Mark {
                    visible: row.item !== null && row.item.side.length > 0 && row.wide
                    lifted: row.hot || row.expanded
                    text: row.item && row.item.side === "client" ? qsTr("Client") : qsTr("Server")
                    tip: row.item && row.item.side === "client" ? qsTr("Only needed on your side; a server does not need it") : qsTr("Only does something on a server")
                }
                Mark {
                    visible: row.item !== null && row.item.channel.length > 0
                    text: row.item ? InstanceWords.channel(row.item.channel) : ""
                    tone: Theme.warning
                    tip: qsTr("The author marked this version as alpha or beta")
                }
                Mark {
                    visible: row.item !== null && row.item.neededByCount > 0 && row.wide && !row.compact
                    iconName: "link"
                    lifted: row.hot || row.expanded
                    text: row.item ? String(row.item.neededByCount) : ""
                    tip: row.item ? qsTr("%Ln other mods here need it", "", row.item.neededByCount) : ""
                }
                Mark {
                    visible: row.sharedWith > 0 && row.wide && !row.compact
                    iconName: "copy-minus"
                    lifted: row.hot || row.expanded
                    text: qsTr("Also in %Ln instances", "", row.sharedWith)
                    tip: qsTr("Stored once on disk and shared, so it takes no extra room here")
                }
                Mark {
                    visible: row.item !== null && row.item.pinned
                    iconName: "pin"
                    lifted: row.hot || row.expanded
                    text: ""
                    // Why it is held, in the words of whoever held it, when they gave a reason.
                    tip: {
                        if (!row.item || !row.item.pinned || !row.content || !row.content.instance)
                            return ""
                        const r = Updates.revision
                        const o = Updates.offer(row.content.instance.instanceId, row.content.updateKey(row.item))
                        return o.heldReason ? qsTr("Pinned: %1").arg(o.heldReason) : qsTr("Pinned at this version. Update all skips it.")
                    }
                }
            }
        }
    }
    Loader {
        x: row.textX
        y: 34
        width: row.width - x - cluster.width - 26
        active: !row.compact
        sourceComponent: Label {
            role: "body"
            objectName: "contentNote"
            color: row.friendly.length > 0 ? Theme.accentText : row.noteColor
            text: row.friendly.length > 0 ? row.friendly : row.note
        }
    }

    // Everything about the file's state sits together at the right edge, in columns
    // that line up down the list.
    Row {
        id: cluster
        anchors.right: parent.right
        anchors.rightMargin: 10
        y: Math.round((row.rowHeight - height) / 2)
        height: 28
        spacing: 12

        // Recommend it or don't: on the row that is pointed at; an answer already given stays. Portal's own answers, so
        // not without the account.
        Loader {
            objectName: "contentRate"
            anchors.verticalCenter: parent.verticalCenter
            active: Reviews.thumbs && row.wide && !row.off && row.item !== null && row.item.favoriteKey.length > 0 && row.item.kind !== "datapack"
            visible: active && item !== null && (item.answer > 0 || !item.resting)
            sourceComponent: RateButtons {
                hit: ({ id: row.item.favoriteKey, type: row.item.kind === "shaderpack" ? "shader" : row.item.kind })
                resting: !row.hot && !row.current
                roomy: false
                stops: false
            }
        }

        // Only for a file a site knows, by its record or by its bytes: a file nobody lists cannot be found again.
        Loader {
            anchors.verticalCenter: parent.verticalCenter
            active: row.item !== null && row.item.favoriteKey.length > 0
            visible: active
            sourceComponent: FavoriteStar {
                objectName: "contentStar"
                fileItem: row.item
                glyphSize: row.compact ? 14 : 15
                reveal: row.hot || row.current
            }
        }

        Loader {
            anchors.verticalCenter: parent.verticalCenter
            active: row.metric.length > 0 && row.wide
            visible: active
            sourceComponent: Label {
                width: 86
                horizontalAlignment: Text.AlignRight
                text: row.metricText
                role: "small"
                tabular: true
                color: row.off ? Theme.textDisabled : Theme.textDim
            }
        }

        Loader {
            anchors.verticalCenter: parent.verticalCenter
            active: row.wide && row.item !== null && row.item.kind === "mod"
            visible: active
            sourceComponent: Label {
                width: 96
                elide: Text.ElideRight
                text: !row.item ? "" : row.item.source === "modrinth" ? "Modrinth" : row.item.source === "curseforge" ? "CurseForge" : qsTr("Local file")
                role: "caption"
                color: row.off ? Theme.textDisabled : row.item && row.item.source.length > 0 ? Theme.textMuted : Theme.textDim
            }
        }

        // Said the way the review says it, the mod's own name, the loader and the game left out; the
        // name as the file gives it is in the tip.
        Label {
            id: versionLabel
            objectName: "contentVersion"
            width: row.wide ? 124 : 88
            horizontalAlignment: Text.AlignRight
            anchors.verticalCenter: parent.verticalCenter
            visible: !update.active
            text: row.item ? row.item.shownVersion : ""
            role: "meta"
            font.capitalization: Font.MixedCase
            elide: Text.ElideMiddle
            color: row.off ? Theme.textDisabled : Theme.textMuted

            HoverHandler {
                id: versionHover
            }
            Tip {
                text: row.item && (versionLabel.truncated || row.item.shownVersion !== row.item.version) ? row.item.version : ""
                shown: versionHover.hovered
            }
        }

        Loader {
            id: update
            visible: active
            anchors.verticalCenter: parent.verticalCenter
            active: row.item !== null && (row.item.hasUpdate || row.item.updating)
            sourceComponent: T.AbstractButton {
                id: chip
                implicitHeight: 24
                implicitWidth: row.wide ? 124 : 88
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                enabled: row.item !== null && !row.item.updating
                onClicked: row.updateRequested()

                Accessible.role: Accessible.Button
                Accessible.name: row.item ? qsTr("Update to %1").arg(row.item.updateVersion) : ""

                contentItem: Item {
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 5

                        Spinner {
                            visible: row.item !== null && row.item.updating
                            size: 11
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Icon {
                            visible: row.item !== null && !row.item.updating
                            name: "arrow-up"
                            size: 11
                            color: row.tint
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            width: Math.min(implicitWidth, chip.width - 30)
                            // CurseForge names a version with a whole title; that goes in the tip and the details.
                            text: !row.item ? "" : row.item.updateVersion.length <= 14 && row.item.updateVersion.indexOf(" ") < 0 ? row.item.updateVersion : qsTr("Update")
                            role: "meta"
                            font.capitalization: Font.MixedCase
                            color: row.tint
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                background: Rectangle {
                    radius: 6
                    color: chip.down ? Theme.alpha(row.tint, 0.32) : chip.hovered ? Theme.alpha(row.tint, 0.24) : Theme.alpha(row.tint, 0.14)
                }
                Tip {
                    text: row.item ? qsTr("Update from %1 to %2").arg(row.item.version).arg(row.item.updateVersion) : ""
                    shown: chip.hovered
                }
            }
        }

        Switch {
            objectName: "rowSwitch"
            quiet: true
            anchors.verticalCenter: parent.verticalCenter
            focusPolicy: Qt.NoFocus
            checked: row.item !== null && row.item.enabled
            enabled: row.item !== null
            // The control flips itself on click; hand the decision back to the file's state.
            onToggled: {
                row.switched(checked)
                checked = Qt.binding(() => row.item !== null && row.item.enabled)
            }
            Accessible.name: row.item ? qsTr("%1 enabled").arg(row.item.name) : ""
        }

        // The place for the menu is kept whether or not the pointer is here, so the switch does not move.
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: 28
            height: 28

            Icon {
                anchors.centerIn: parent
                visible: !more.active
                name: "chevron-down"
                size: 14
                color: Theme.textDim
                rotation: row.expanded ? 180 : 0
                opacity: row.expanded ? 1 : 0.55

                Behavior on rotation {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
            }
            Loader {
                id: more
                anchors.fill: parent
                active: row.hot
                sourceComponent: IconButton {
                    extent: 28
                    iconName: "ellipsis"
                    tip: qsTr("More")
                    focusPolicy: Qt.NoFocus
                    onClicked: row.menuRequested(row.width - 38, row.rowHeight)
                }
            }
        }
    }

    Loader {
        id: detail
        x: row.textX
        y: row.rowHeight + 2
        width: row.width - x - 10
        active: row.expanded && row.item !== null
        source: "InstanceContentDetail.qml"
        onLoaded: {
            item.item = Qt.binding(() => row.item)
            item.content = Qt.binding(() => row.content)
            item.tint = Qt.binding(() => row.tint)
            item.jumpRequested.connect(row.jumpRequested)
            item.updateRequested.connect(row.updateRequested)
            item.versionRequested.connect(row.versionRequested)
            item.settingsRequested.connect(row.settingsRequested)
            item.modSettings = Qt.binding(() => row.modSettings)
            item.switched.connect(row.switched)
            item.removeRequested.connect(row.removeRequested)
            item.walked.connect(row.detailsWalked)
            item.walkedOut.connect(row.detailsLeft)
        }
    }
}

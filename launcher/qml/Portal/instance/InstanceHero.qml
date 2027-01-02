import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../friends"
import "../Format.js" as Format

// The banner at the top of the instance page: cover art, identity, Play and
// the secondary actions. `collapse` runs from 0 (tall) to 1 (slim bar).
Item {
    id: hero

    property var instance: null
    property var detail: null
    property color tint: Theme.accent
    property real collapse: 0

    signal back()
    signal openTab(string key)
    signal renameRequested()
    signal personalizeRequested()
    signal changeGameRequested()
    signal duplicateRequested()
    signal exportRequested()
    signal shareRequested(string view)
    signal deleteRequested()
    signal packVersionsRequested()
    signal reviewRequested()

    readonly property real c: Math.max(0, Math.min(1, collapse))
    readonly property bool onArt: banner.ready
    readonly property color ink: onArt ? Theme.onArt : Theme.text
    readonly property color inkMuted: onArt ? Theme.onArtMuted : Theme.textMuted
    readonly property LaunchState launch: LaunchState {
        instance: hero.instance
    }
    readonly property real tileSize: mix(roomy ? 72 : 64, 36)
    // The name as large as Discover sets a project's, while the banner is tall and wide enough for it.
    readonly property bool roomy: width >= 900
    readonly property real tileX: mix(28, 58)
    readonly property real tileY: height - mix(22, 14) - tileSize

    function mix(a, b) {
        return a + (b - a) * c
    }

    component HeroButton: T.Button {
        id: hb

        property string iconName
        property string tip: ""
        property bool onArt: true
        readonly property color tone: onArt ? Theme.onArt : hovered || down ? Theme.text : Theme.textMuted

        implicitHeight: Theme.controlHeight
        implicitWidth: text.length > 0 ? content.implicitWidth + 24 : Theme.controlHeight
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        // Qt presses a button on Space alone.
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
        scale: down ? Theme.pressScale : 1

        Accessible.role: Accessible.Button
        Accessible.name: text.length > 0 ? text : tip

        Behavior on scale {
            NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
        }

        contentItem: Item {
            Row {
                id: content
                anchors.centerIn: parent
                spacing: 7

                Icon {
                    name: hb.iconName
                    size: 16
                    color: hb.tone
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    visible: hb.text.length > 0
                    text: hb.text
                    role: "strong"
                    color: hb.tone
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
        background: Rectangle {
            radius: Theme.radius
            color: hb.onArt ? (hb.down ? Theme.artPlateDown : hb.hovered ? Theme.artPlateHover : Theme.artPlate)
                            : (hb.down ? Theme.pressed : hb.hovered ? Theme.hover : Theme.surface)

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }
            FocusRing {
                visible: hb.visualFocus
            }
        }
        // As on Button and IconButton: a press puts the tip away until the pointer has left and come
        // back, and the menu the press opened has closed.
        property bool tipSpent: false
        property bool tipLeft: false
        property var tipBefore: []

        function overlayShown() {
            const overlay = T.Overlay.overlay
            const tipItem = TipHost.popup.contentItem ? TipHost.popup.contentItem.parent : null
            const out = []
            if (!overlay)
                return out
            for (let i = 0; i < overlay.children.length; i++) {
                const c = overlay.children[i]
                if (c.visible && c !== tipItem)
                    out.push(c)
            }
            return out
        }
        function tipPress() {
            if (!hovered)
                return
            tipSpent = true
            tipLeft = false
            tipBefore = overlayShown()
        }
        onPressed: tipPress()
        onClicked: if (!tipSpent) tipPress()
        onHoveredChanged: {
            if (!hovered) {
                tipLeft = true
            } else if (tipSpent && tipLeft && !overlayShown().some(c => tipBefore.indexOf(c) < 0)) {
                tipSpent = false
                tipBefore = []
            }
        }

        // Most of these are a bare icon, so the keyboard gets the name too.
        Tip {
            text: hb.tip
            shown: (hb.hovered && !hb.tipSpent || hb.visualFocus) && !hb.down
        }
    }

    // Rows of the tab underneath scroll below the banner; do not let them
    // take hover or clicks through it.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
    }

    // The banner is a surface of its own. Without this, a picture that has not arrived yet (or one
    // that never does) lets the rows of the tab underneath show through the slim bar.
    Rectangle {
        anchors.fill: parent
        topLeftRadius: 13
        color: Theme.window
    }

    InstanceArt {
        id: banner
        anchors.fill: parent
        instance: hero.instance
        layout: "banner"
        topLeftRadius: 13
        topRightRadius: 0
        bottomRadius: 0
        decodeSize: Qt.size(1536, 1024)
        // In the dark look the picture ends in the page itself, so the banner has no bottom edge.
        scrim: Theme.dark ? 1.0 : 0.985
        scrimTone: Theme.dark ? Theme.window : "black"
        // Full strength by the line the name stands on, so nothing in the picture reads through the small print under it.
        scrimFrom: 0.14
        scrimTo: 0.74
        dim: hero.mix(0.16, 0.52)
    }

    HeroButton {
        id: backButton
        objectName: "instanceBack"
        x: 14
        y: hero.mix(12, 15)
        iconName: "arrow-left"
        tip: qsTr("Back")
        onArt: hero.onArt
        onClicked: hero.back()
    }

    PackIcon {
        id: tile
        x: hero.tileX
        y: hero.tileY
        width: hero.tileSize
        height: hero.tileSize
        source: hero.instance ? hero.instance.icon : ""
        decodeSize: Qt.size(144, 144)
    }

    Label {
        id: nameLabel
        objectName: "instanceName"
        x: tile.x + tile.width + hero.mix(16, 12)
        y: hero.tileY + hero.mix(hero.roomy ? 42 : 32, 16) - baselineOffset
        width: Math.max(80, actions.x - x - 24)
        text: hero.instance ? hero.instance.name : ""
        role: "display"
        font.pixelSize: hero.mix(hero.roomy ? 46 : 32, 20)
        // A long name is set smaller before any of it is cut.
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: Math.round(hero.mix(hero.roomy ? 28 : 22, 16))
        color: hero.ink
    }

    Row {
        id: meta
        x: nameLabel.x
        y: hero.tileY + hero.mix(hero.roomy ? 54 : 43, 24)
        spacing: 10

        Label {
            visible: hero.instance !== null && hero.instance.running
            anchors.verticalCenter: parent.verticalCenter
            text: hero.launch.aside ? qsTr("Set aside") : qsTr("Playing now")
            role: "meta"
            font.weight: Font.DemiBold
            color: hero.ink
        }
        StatusPill {
            visible: hero.launch.phase === "starting" || hero.launch.phase === "failed"
            anchors.verticalCenter: parent.verticalCenter
            text: hero.launch.word
            tone: hero.launch.tone
            iconName: hero.launch.phase === "failed" ? "triangle-alert" : ""
        }
        StatusPill {
            visible: hero.instance !== null && hero.instance.fetching
            anchors.verticalCenter: parent.verticalCenter
            text: hero.instance ? qsTr("Downloading %1%").arg(Math.round(hero.instance.progress * 100)) : ""
            tone: Theme.onArt
            iconName: "download"
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            // An unreadable component list is said as that, not as a version.
            text: !hero.instance ? "" : hero.instance.versionKnown ? hero.instance.mcVersion : qsTr("mmc-pack.json cannot be read")
            role: "meta"
            color: hero.instance && !hero.instance.versionKnown ? Theme.danger : hero.ink
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: hero.instance ? (hero.instance.loader + (hero.detail && hero.detail.loaderVersion.length > 0 ? " " + hero.detail.loaderVersion : "")) : ""
            role: "meta"
            color: hero.instance ? (hero.onArt && !Theme.dark ? Theme.onArt : Theme.loaderColor(hero.instance.loader)) : hero.ink
        }
        // Whole facts drop out, last played first, before any of them is cut off.
        Label {
            id: tail
            anchors.verticalCenter: parent.verticalCenter
            readonly property real room: Math.max(0, actions.x - meta.x - x - 24)
            width: Math.max(0, Math.min(implicitWidth, room))
            role: "meta"
            color: hero.inkMuted
            text: tailTwo.implicitWidth <= room ? (tailFull.implicitWidth <= room ? tailFull.text : tailTwo.text) : tailOne.text
        }
        // Advancements earned this week in the worlds (as the world cards count them), when there are
        // any and room for them; opens the numbers.
        T.AbstractButton {
            id: fresh
            readonly property int count: {
                Stats.revision
                if (!hero.instance)
                    return 0
                return (Stats.game(hero.instance.instanceId).places || []).filter(p => p.kind === "world").reduce((n, p) => n + (p.recent || 0), 0)
            }
            visible: count > 0 && tail.text === tailFull.text && tail.x + tail.width + 16 + implicitWidth < actions.x - meta.x - 24
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: freshRow.implicitWidth
            implicitHeight: 20
            focusPolicy: Qt.TabFocus
            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
            Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
            hoverEnabled: true
            Accessible.role: Accessible.Link
            Accessible.name: freshLabel.text
            onClicked: hero.openTab("stats")

            contentItem: Row {
                id: freshRow
                spacing: 5
                Icon {
                    name: "trophy"
                    size: 11
                    color: hero.ink
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    id: freshLabel
                    text: qsTr("%Ln advancements in the last 7 days", "", fresh.count)
                    role: "meta"
                    color: fresh.hovered ? hero.ink : hero.inkMuted
                    font.underline: fresh.hovered
                    anchors.verticalCenter: parent.verticalCenter
                }
                // Says it goes somewhere, under the pointer or the keyboard; its room is kept so nothing moves.
                Icon {
                    name: "chevron-right"
                    size: 11
                    color: hero.ink
                    opacity: fresh.hovered || fresh.visualFocus ? 1 : 0
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            background: FocusRing {
                visible: fresh.visualFocus
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }
    }

    // The instance on screen is read for its numbers, off the interface thread, for the line above.
    onInstanceChanged: if (instance) Qt.callLater(() => { if (hero.instance) Stats.want(hero.instance.instanceId) })

    readonly property var facts: {
        const inst = instance
        if (!inst)
            return []
        const parts = []
        // Nothing until they are counted: a pack that is only being read has no "0 mods".
        if (inst.modCount > 0)
            parts.push(qsTr("%Ln mods", "", inst.modCount))
        parts.push(inst.playtime >= 60 ? qsTr("%1 played").arg(Format.playtime(inst.playtime)) : parts.length > 0 ? qsTr("not played yet") : qsTr("Not played yet"))
        if (inst.lastPlayed > 0 && !inst.running)
            parts.push(qsTr("last played %1").arg(Format.agoInside(inst.lastPlayed)))
        return parts
    }

    // Same type as the visible line, only there to be measured.
    Label { id: tailFull; visible: false; role: "meta"; text: hero.facts.join(", ") }
    Label { id: tailTwo; visible: false; role: "meta"; text: hero.facts.slice(0, 2).join(", ") }
    Label { id: tailOne; visible: false; role: "meta"; text: hero.facts.slice(0, 1).join(", ") }

    // The launch along the bottom edge of the banner, as on a card.
    LaunchLine {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 3
        instance: hero.instance
        tone: hero.tint
    }

    Row {
        id: actions
        anchors.right: parent.right
        anchors.rightMargin: 28
        y: hero.height - hero.mix(22, 11) - height
        height: Theme.controlHeightLg
        spacing: 8

        HeroButton {
            objectName: "instancePackVersions"
            visible: hero.instance !== null && !!hero.instance.pack.project
            anchors.verticalCenter: parent.verticalCenter
            iconName: "package"
            text: hero.width >= 1000 ? qsTr("Pack versions") : ""
            tip: qsTr("Modpack versions and updates")
            onArt: hero.onArt
            onClicked: hero.packVersionsRequested()
        }
        HeroButton {
            objectName: "instanceShare"
            anchors.verticalCenter: parent.verticalCenter
            iconName: hero.detail && hero.detail.sharing.shared ? "users" : "send"
            text: hero.width > 1100 ? (hero.detail && hero.detail.sharing.shared ? qsTr("Shared") : qsTr("Share")) : ""
            tip: hero.detail && hero.detail.sharing.shared ? qsTr("Manage sharing") : qsTr("Share with friends")
            onArt: hero.onArt
            onClicked: hero.shareRequested("")
        }
        HeroButton {
            anchors.verticalCenter: parent.verticalCenter
            iconName: "folder-open"
            tip: qsTr("Open folder")
            onArt: hero.onArt
            onClicked: App.openLegacy("folder", hero.instance.instanceId)
        }
        HeroButton {
            id: moreButton
            objectName: "instanceMore"
            anchors.verticalCenter: parent.verticalCenter
            iconName: "ellipsis"
            tip: qsTr("More")
            onArt: hero.onArt
            onClicked: moreMenu.popup(moreButton, 0, moreButton.height + 6)

            Menu {
                id: moreMenu
                MenuItem {
                    text: qsTr("Rename")
                    iconName: "pencil"
                    onTriggered: hero.renameRequested()
                }
                MenuItem {
                    text: qsTr("Change icon and cover")
                    iconName: "image"
                    onTriggered: hero.personalizeRequested()
                }
                MenuItem {
                    text: hero.instance && hero.instance.pinned ? qsTr("Unpin from sidebar") : qsTr("Pin to sidebar")
                    iconName: hero.instance && hero.instance.pinned ? "pin-off" : "pin"
                    onTriggered: Library.togglePinned(hero.instance)
                }
                // Only a pack that has a page to say it on; the page says so when it is too early.
                MenuItem {
                    objectName: "instanceReview"
                    visible: hero.instance !== null && !!hero.instance.pack.project && Reviews.available
                    text: qsTr("Write a review")
                    iconName: "message-square"
                    onTriggered: hero.reviewRequested()
                }
                MenuItem {
                    objectName: "instanceChangeGame"
                    text: qsTr("Change version or loader")
                    iconName: "git-branch"
                    onTriggered: hero.changeGameRequested()
                }
                MenuItem {
                    objectName: "instanceDownloadFiles"
                    enabled: hero.instance !== null && !hero.instance.fetching && !hero.instance.running && !hero.instance.launching
                    text: hero.instance && hero.instance.fetching ? qsTr("Downloading the game files") : qsTr("Download all game files now")
                    iconName: "download"
                    onTriggered: Library.downloadGameFiles(hero.instance)
                }
                MenuItem {
                    objectName: "instanceRepairFiles"
                    enabled: hero.instance !== null && !hero.instance.fetching && !hero.instance.running && !hero.instance.launching
                    text: qsTr("Check and repair game files")
                    iconName: "shield-check"
                    onTriggered: Library.repairGameFiles(hero.instance)
                }
                MenuSeparator {}
                MenuItem {
                    objectName: "instanceHelp"
                    visible: HelpDesk.available
                    text: qsTr("Ask a friend for help")
                    iconName: "life-buoy"
                    onTriggered: ShareFlow.askForHelp(hero.instance.instanceId)
                }
                MenuItem {
                    objectName: "instanceDuplicate"
                    text: qsTr("Duplicate")
                    iconName: "copy"
                    onTriggered: hero.duplicateRequested()
                }
                MenuItem {
                    objectName: "instanceExport"
                    text: qsTr("Export")
                    iconName: "package"
                    onTriggered: hero.exportRequested()
                }
                MenuSeparator {}

                MenuItem {
                    objectName: "instanceArchive"
                    enabled: hero.instance !== null && !hero.instance.running && !hero.instance.launching
                    text: qsTr("Archive")
                    iconName: "archive"
                    onTriggered: LibraryFlow.archive(hero.instance.instanceId)
                }
                MenuItem {
                    text: qsTr("Delete")
                    iconName: "trash-2"
                    destructive: true
                    onTriggered: hero.deleteRequested()
                }
            }
        }
        Item {
            width: 4
            height: 1
        }
        InstanceLaunchButton {
            anchors.verticalCenter: parent.verticalCenter
            instance: hero.instance
            detail: hero.detail
            tint: hero.tint
            onSettingsRequested: hero.openTab("settings")
        }
    }
}

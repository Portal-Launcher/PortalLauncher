import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "Units.js" as Units

// Something to play before setup ends: plain Minecraft in one click, one of
// the most downloaded modpacks, or nothing. Plain Minecraft is made by the
// library, a pack is installed by Discover; choosing shows how far that is,
// and the way forward becomes Play for someone who is signed in.
SetupStep {
    id: step

    readonly property string phase: Setup.firstState
    readonly property var chosen: Setup.first
    // Starting the game needs an account.
    readonly property bool canPlay: Accounts.count > 0
    readonly property bool versionKnown: Setup.latestVersion.length > 0

    title: qsTr("Your first instance")
    lead: phase === "idle" ? qsTr("Pick one and Portal sets it up now. Each setup like this is called an instance; you can have as many as you like.")
        : phase === "ready" ? (canPlay ? qsTr("%1 is ready. It is in your library whenever you want it.") : qsTr("%1 is in your library. Sign in from the sidebar when you want to play it.")).arg(chosen ? chosen.name : "")
        : phase === "failed" ? qsTr("%1 could not be set up. Pick something else, or carry on and try again later.").arg(chosen ? chosen.name : "")
        : qsTr("Setting up %1. No need to wait here; it finishes on its own.").arg(chosen ? chosen.name : "")
    primaryLabel: canPlay ? qsTr("Play") : qsTr("Continue")
    primaryIcon: canPlay ? "play" : ""
    primaryShown: phase === "ready" || (phase === "downloading" && canPlay)
    primaryEnabled: phase === "ready"
    secondaryLabel: phase === "idle" ? "" : phase === "failed" ? qsTr("Continue") : phase === "ready" ? (canPlay ? qsTr("Not now") : "") : qsTr("Continue without waiting")
    bodyNatural: phase === "idle" ? choices.height : job.height

    function primary() {
        if (phase === "idle") {
            if (versionKnown)
                Setup.createFirst("")
        } else if (phase === "ready") {
            if (canPlay)
                Setup.playFirst()
            host.next()
        }
    }

    Component.onCompleted: Setup.loadPacks()

    function secondary() {
        host.next()
    }

    // Called by the flow once the step has focus.
    function arrived() {
        if (host.keyboardDriven && phase === "idle")
            vanilla.forceActiveFocus(Qt.TabFocusReason)
    }

    component Choice: T.AbstractButton {
        id: choice

        default property alias inside: slot.data

        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        scale: down ? Theme.pressScaleLarge : 1
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()

        Accessible.role: Accessible.Button

        Behavior on scale {
            NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
        }

        // A card answers a hover with a step of tone, as every card does; it does not lift.
        background: Item {
            Rectangle {
                id: plate
                anchors.fill: parent
                radius: Theme.radiusLg
                color: choice.hovered ? Theme.raised : Theme.surface
                border.width: 1
                border.color: choice.hovered ? Theme.lineStrong : Theme.line

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
            }
            FocusRing {
                visible: choice.visualFocus
                ringRadius: Theme.radiusLg
            }
        }
        contentItem: Item {
            id: slot
        }
    }

    // The three choices. The packs panel decides how tall they are; the other
    // two stretch to match it.
    Item {
        id: choices
        width: parent.width
        height: packs.height
        opacity: step.phase === "idle" ? 1 : 0
        visible: opacity > 0

        readonly property real gap: 16
        readonly property real firstWidth: Math.round((width - 2 * gap) * 0.28)
        readonly property real packsWidth: Math.round((width - 2 * gap) * 0.47)

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }

        Choice {
            id: vanilla
            objectName: "chooseVanilla"
            width: choices.firstWidth
            height: parent.height
            focus: true
            enabled: step.versionKnown
            Accessible.name: step.versionKnown ? qsTr("Set up Minecraft %1 now").arg(Setup.latestVersion) : qsTr("Minecraft")
            Keys.onRightPressed: (packGrid.count > 0 ? packGrid.itemAt(0) : own).forceActiveFocus(Qt.TabFocusReason)
            onClicked: Setup.createFirst("")

            // the words under the art take what they need, the art takes the rest
            readonly property real textHeight: vanillaText.height + 32

            Cover {
                x: 1
                y: 1
                width: parent.width - 2
                height: parent.height - vanilla.textHeight - 1
                topRadius: Theme.radiusLg - 1
                bottomRadius: 0
                source: Setup.vanillaCover
                // Mojang's picture is a painting; only the stand-in is pixel art.
                pixelated: !Setup.vanillaCover.toString().startsWith("image://discover/")
                decodeSize: Qt.size(540, 540)
                fade: true
                zoom: vanilla.hovered ? Theme.artZoom : 1
                scrim: 0.2

                Behavior on zoom {
                    NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
            }
            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 14
                y: parent.height - vanilla.textHeight - height / 2
                width: 44
                height: 44
                radius: 22
                color: vanilla.hovered ? Theme.accentHover : Theme.accent
                border.width: 3
                border.color: vanilla.hovered ? Theme.raised : Theme.surface

                Icon {
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: 1
                    name: "play"
                    size: 17
                    color: Theme.accentInk
                }
            }
            Column {
                id: vanillaText
                x: 16
                y: parent.height - vanilla.textHeight + 16
                width: parent.width - 32
                spacing: 4

                Label {
                    width: parent.width - 44
                    text: step.versionKnown ? qsTr("Minecraft %1").arg(Setup.latestVersion) : qsTr("Minecraft")
                    role: "heading"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    width: parent.width
                    text: step.versionKnown ? qsTr("The newest release with nothing added, in one click.")
                        : Catalog.loading ? qsTr("Fetching the list of versions.")
                        : qsTr("The list of versions could not be fetched. Check the connection; you can create an instance later from the library.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
        }

        Panel {
            id: packs
            x: choices.firstWidth + choices.gap
            width: choices.packsWidth
            height: gridBox.y + gridBox.height + 16

            readonly property real tileWidth: Math.floor((width - 32 - 20) / 3)

            Column {
                id: packsHead
                x: 16
                y: 14
                width: parent.width - 32
                spacing: 3

                Label {
                    width: parent.width
                    text: qsTr("A popular modpack")
                    role: "heading"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    width: parent.width
                    text: qsTr("The most downloaded right now. Its mods and settings come with it.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
            }

            Item {
                id: gridBox
                x: 16
                y: packsHead.y + packsHead.height + 14
                width: parent.width - 32
                // Two rows of tiles, whether or not the list has arrived.
                height: Math.max(grid.height, 2 * (Math.round(packs.tileWidth * 9 / 16) + 46) + 12)

                Row {
                    visible: Setup.packsState !== "ready"
                    anchors.centerIn: parent
                    spacing: 10

                    Spinner {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: Setup.packsState !== "error"
                        size: 16
                        running: visible
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, gridBox.width - 40)
                        text: Setup.packsState === "error" ? qsTr("The pack sites could not be reached. Discover has them once you are online.") : qsTr("Fetching the list")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }

                Grid {
                    id: grid
                    columns: 3
                    columnSpacing: 10
                    rowSpacing: 12

                    Repeater {
                        id: packGrid
                        model: Setup.packs

                        T.AbstractButton {
                            id: tile

                            required property var modelData
                            required property int index

                            objectName: "choosePack-" + index
                            width: packs.tileWidth
                            height: art.height + 6 + tileName.height + 3 + tileMeta.height + 2
                            hoverEnabled: true
                            focusPolicy: Qt.StrongFocus
                            scale: down ? Theme.pressScale : 1
                            onClicked: Setup.createFirst(modelData.packId)
                            Keys.onReturnPressed: clicked()
                            Keys.onEnterPressed: clicked()
                            Keys.onRightPressed: (index < packGrid.count - 1 ? packGrid.itemAt(index + 1) : own).forceActiveFocus(Qt.TabFocusReason)
                            Keys.onLeftPressed: (index > 0 ? packGrid.itemAt(index - 1) : vanilla.enabled ? vanilla : tile).forceActiveFocus(Qt.TabFocusReason)
                            // Past the last row or the first, the arrow goes on out of the grid (to Back below).
                            Keys.onDownPressed: event => {
                                event.accepted = index - index % 3 + 3 < packGrid.count
                                if (event.accepted)
                                    packGrid.itemAt(Math.min(packGrid.count - 1, index + 3)).forceActiveFocus(Qt.TabFocusReason)
                            }
                            Keys.onUpPressed: event => {
                                event.accepted = index - 3 >= 0
                                if (event.accepted)
                                    packGrid.itemAt(index - 3).forceActiveFocus(Qt.TabFocusReason)
                            }

                            Accessible.role: Accessible.Button
                            Accessible.name: modelData.mcVersion.length > 0 ? qsTr("%1, Minecraft %2, %3").arg(modelData.name).arg(modelData.mcVersion).arg(modelData.loader) : modelData.name

                            Behavior on scale {
                                NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
                            }

                            background: Item {
                                FocusRing {
                                    visible: tile.visualFocus
                                }
                            }
                            contentItem: Item {
                                Cover {
                                    id: art
                                    width: parent.width
                                    height: Math.round(width * 9 / 16)
                                    radius: Theme.radius
                                    source: tile.modelData.cover
                                    decodeSize: Qt.size(384, 216)
                                    zoom: tile.hovered ? Theme.artZoom : 1
                                    scrim: tile.hovered ? 0.5 : 0.1

                                    Behavior on zoom {
                                        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                                    }
                                    Behavior on scrim {
                                        NumberAnimation { duration: Theme.normal }
                                    }
                                }
                                Rectangle {
                                    anchors.fill: art
                                    radius: Theme.radius
                                    color: "transparent"
                                    border.width: 1
                                    border.color: tile.hovered ? Theme.accent : Theme.line
                                }
                                StatusPill {
                                    visible: (tile.hovered || tile.visualFocus) && tile.modelData.downloads > 0
                                    anchors.right: art.right
                                    anchors.bottom: art.bottom
                                    anchors.margins: 6
                                    text: Units.downloads(tile.modelData.downloads)
                                    tone: Theme.onArt
                                    iconName: "download"
                                }
                                Label {
                                    id: tileName
                                    y: art.height + 6
                                    width: parent.width
                                    text: tile.modelData.name
                                    role: "small"
                                    font.weight: Font.Medium
                                    color: tile.hovered ? Theme.text : Theme.textMuted
                                    wrapMode: Text.WordWrap
                                    elide: Text.ElideNone
                                }
                                Row {
                                    id: tileMeta
                                    y: tileName.y + tileName.height + 3
                                    spacing: 6

                                    Label {
                                        text: tile.modelData.mcVersion
                                        role: "meta"
                                        color: Theme.textDim
                                    }
                                    Label {
                                        text: tile.modelData.loader
                                        role: "meta"
                                        color: Theme.loaderColor(tile.modelData.loader)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Choice {
            id: own
            objectName: "chooseOwn"
            x: packs.x + packs.width + choices.gap
            width: parent.width - x
            height: parent.height
            Accessible.name: qsTr("I'll set this up myself")
            Keys.onLeftPressed: (packGrid.count > 0 ? packGrid.itemAt(packGrid.count - 1) : vanilla).forceActiveFocus(Qt.TabFocusReason)
            onClicked: step.host.next()

            // The quiet option has the same build as the first card: art on top,
            // words below, so nothing in it floats in empty space.
            readonly property real textHeight: ownText.height + 32

            // Dark in both looks, like the cover on the first card, with the
            // portal on it. It turns while the card is hovered.
            Rectangle {
                x: 1
                y: 1
                width: parent.width - 2
                height: parent.height - own.textHeight - 1
                topLeftRadius: Theme.radiusLg - 1
                topRightRadius: Theme.radiusLg - 1
                gradient: Gradient {
                    GradientStop { position: 0; color: Theme.obsidian }
                    GradientStop { position: 1; color: Theme.mix(Theme.obsidian, Theme.accent, 0.12) }
                }

                PortalArt {
                    anchors.fill: parent
                    anchors.margins: Theme.radiusLg
                    darkGround: true
                    hovered: own.hovered
                    fill: 0.82
                }
            }
            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 14
                y: parent.height - own.textHeight - height / 2
                width: 44
                height: 44
                radius: 22
                color: own.hovered ? Theme.hover : Theme.raised
                border.width: 3
                border.color: own.hovered ? Theme.raised : Theme.surface

                Icon {
                    anchors.centerIn: parent
                    name: "sliders-horizontal"
                    size: 18
                    color: own.hovered ? Theme.text : Theme.textMuted
                }
            }
            Column {
                id: ownText
                x: 16
                y: parent.height - own.textHeight + 16
                width: parent.width - 32
                spacing: 4

                Label {
                    width: parent.width - 44
                    text: qsTr("I'll set this up myself")
                    role: "heading"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    width: parent.width
                    text: qsTr("Start with an empty library. Create an instance, import a file or browse whenever you like.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
                Item {
                    width: 1
                    height: 4
                }
                Row {
                    spacing: 6

                    Label {
                        text: qsTr("Skip")
                        role: "strong"
                        color: own.hovered ? Theme.text : Theme.textMuted
                    }
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "arrow-right"
                        size: 14
                        color: own.hovered ? Theme.text : Theme.textMuted
                    }
                }
            }
        }
    }

    // The download.
    Panel {
        id: job
        width: parent.width
        height: step.compact ? 216 : 252
        radius: Theme.radiusXl
        opacity: step.phase !== "idle" ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.normal }
        }

        Cover {
            id: jobCover
            x: 18
            y: 18
            height: parent.height - 36
            width: Math.round(height * 16 / 9)
            radius: Theme.radiusLg
            source: step.chosen ? step.chosen.cover : ""
            pixelated: step.chosen !== null && !step.chosen.pack
            decodeSize: Qt.size(384, 216)
        }

        Item {
            anchors.left: jobCover.right
            anchors.leftMargin: 24
            anchors.right: parent.right
            anchors.rightMargin: 24
            y: 22
            height: parent.height - 44

            Label {
                id: jobName
                width: parent.width
                text: step.chosen ? step.chosen.name : ""
                role: "heading"
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Row {
                id: jobMeta
                y: jobName.height + 5
                spacing: 8

                Label {
                    text: step.chosen ? step.chosen.mcVersion : ""
                    role: "meta"
                    color: Theme.textMuted
                }
                Label {
                    text: step.chosen ? step.chosen.loader : ""
                    role: "meta"
                    color: step.chosen ? Theme.loaderColor(step.chosen.loader) : Theme.textDim
                }
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 10
                width: parent.width
                spacing: 10

                Row {
                    spacing: 8

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: step.phase === "ready" || step.phase === "failed"
                        name: step.phase === "ready" ? "circle-check" : "circle-alert"
                        size: 15
                        color: step.phase === "ready" ? Theme.positive : Theme.danger
                    }
                    Label {
                        // A job that cannot say how far it is gets no made-up number.
                        text: step.phase === "ready" ? qsTr("In your library")
                            : step.phase === "failed" ? qsTr("That did not work")
                            : Setup.firstProgress >= 0 ? qsTr("%1 percent").arg(Math.floor(Setup.firstProgress * 100))
                            : qsTr("Working on it")
                        role: "title"
                        tabular: true
                    }
                }
                ProgressBar {
                    width: parent.width
                    height: 6
                    visible: step.phase !== "failed"
                    indeterminate: step.phase === "downloading" && Setup.firstProgress < 0
                    value: step.phase === "ready" ? 1 : Math.max(0, Setup.firstProgress)
                    tone: step.phase === "ready" ? Theme.positive : Theme.accent
                }
                Label {
                    width: parent.width
                    text: step.phase === "failed" ? Setup.firstError : Setup.firstDetail
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }

            Button {
                id: undo
                objectName: "chooseAgain"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: -6
                // Making an instance cannot be called off; a pack download can.
                visible: Setup.firstCancellable || step.phase === "failed"
                variant: "ghost"
                size: "sm"
                text: step.phase === "failed" ? qsTr("Choose something else") : qsTr("Stop and choose something else")
                onClicked: Setup.cancelFirst()
            }
        }
    }
}


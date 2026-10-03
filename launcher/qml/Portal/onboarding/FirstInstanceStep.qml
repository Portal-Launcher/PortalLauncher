import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "Units.js" as Units

// Something to play before setup ends: plain Minecraft in one click, one of
// six popular modpacks, or nothing. Choosing shows the download; the way
// forward becomes Play.
SetupStep {
    id: step

    readonly property string phase: Setup.firstState
    readonly property var chosen: Setup.first

    title: qsTr("What do you want to play?")
    lead: phase === "idle" ? qsTr("Pick one and Portal sets it up now. Each setup like this is called an instance; you can have as many as you like.")
        : phase === "ready" ? qsTr("%1 is ready. It is in your library whenever you want it.").arg(chosen ? chosen.name : "")
        : qsTr("Setting up %1. No need to wait here; it finishes on its own.").arg(chosen ? chosen.name : "")
    primaryLabel: qsTr("Play")
    primaryIcon: "play"
    primaryShown: phase !== "idle"
    primaryEnabled: phase === "ready"
    secondaryLabel: phase === "idle" ? "" : phase === "ready" ? qsTr("Not now") : qsTr("Continue without waiting")
    bodyNatural: phase === "idle" ? choices.height : job.height

    function primary() {
        if (phase === "idle") {
            Setup.createFirst("")
        } else if (phase === "ready") {
            Setup.playFirst()
            host.next()
        }
    }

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
        scale: down ? 0.985 : 1
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()

        Accessible.role: Accessible.Button

        Behavior on scale {
            NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
        }

        transform: Translate {
            y: choice.hovered ? -3 : 0
            Behavior on y {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }

        background: Item {
            RectangularShadow {
                anchors.fill: plate
                offset.y: 12
                radius: plate.radius
                blur: 30
                color: Qt.rgba(0, 0, 0, Theme.dark ? 0.5 : 0.18)
                opacity: choice.hovered ? 1 : 0
                visible: opacity > 0

                Behavior on opacity {
                    NumberAnimation { duration: Theme.normal }
                }
            }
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
            Accessible.name: qsTr("Play Minecraft %1 now").arg(Setup.latestVersion)
            Keys.onRightPressed: packGrid.itemAt(0).forceActiveFocus(Qt.TabFocusReason)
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
                pixelated: true
                decodeSize: Qt.size(384, 216)
                zoom: vanilla.hovered ? 1.06 : 1
                scrim: 0.2

                Behavior on zoom {
                    NumberAnimation { duration: Theme.slow * 1.6; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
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
                    text: qsTr("Minecraft %1").arg(Setup.latestVersion)
                    role: "heading"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    width: parent.width
                    text: qsTr("The newest release with nothing added. One click, about a minute.")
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
                    text: qsTr("Six that people play most. Mods, settings and Java all come with it.")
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
                height: grid.height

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
                            scale: down ? 0.97 : 1
                            onClicked: Setup.createFirst(modelData.packId)
                            Keys.onReturnPressed: clicked()
                            Keys.onEnterPressed: clicked()
                            Keys.onRightPressed: (index < 5 ? packGrid.itemAt(index + 1) : own).forceActiveFocus(Qt.TabFocusReason)
                            Keys.onLeftPressed: (index > 0 ? packGrid.itemAt(index - 1) : vanilla).forceActiveFocus(Qt.TabFocusReason)
                            Keys.onDownPressed: packGrid.itemAt(Math.min(5, index + 3)).forceActiveFocus(Qt.TabFocusReason)
                            Keys.onUpPressed: packGrid.itemAt(Math.max(0, index - 3)).forceActiveFocus(Qt.TabFocusReason)

                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("%1, Minecraft %2, %3").arg(modelData.name).arg(modelData.mcVersion).arg(modelData.loader)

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
                                    pixelated: true
                                    decodeSize: Qt.size(384, 216)
                                    zoom: tile.hovered ? 1.08 : 1
                                    scrim: tile.hovered ? 0.5 : 0.1

                                    Behavior on zoom {
                                        NumberAnimation { duration: Theme.slow * 1.6; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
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
                                    visible: tile.hovered
                                    anchors.right: art.right
                                    anchors.bottom: art.bottom
                                    anchors.margins: 6
                                    text: Units.bytes(tile.modelData.bytes)
                                    tone: "#ffffff"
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
            Keys.onLeftPressed: packGrid.itemAt(5).forceActiveFocus(Qt.TabFocusReason)
            onClicked: step.host.next()

            // The quiet option has the same build as the first card: art on top,
            // words below, so nothing in it floats in empty space.
            readonly property real textHeight: ownText.height + 32

            Cover {
                x: 1
                y: 1
                width: parent.width - 2
                height: parent.height - own.textHeight - 1
                topRadius: Theme.radiusLg - 1
                bottomRadius: 0
                source: Setup.ownCover
                pixelated: true
                decodeSize: Qt.size(384, 216)
                zoom: own.hovered ? 1.06 : 1
                scrim: own.hovered ? 0.3 : 0.5

                Behavior on zoom {
                    NumberAnimation { duration: Theme.slow * 1.6; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
                Behavior on scrim {
                    NumberAnimation { duration: Theme.normal }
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
            pixelated: true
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
                Label {
                    visible: step.chosen !== null && step.chosen.modCount > 0
                    text: step.chosen ? qsTr("%1 mods").arg(step.chosen.modCount) : ""
                    role: "meta"
                    color: Theme.textDim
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
                        visible: step.phase === "ready"
                        name: "circle-check"
                        size: 15
                        color: Theme.positive
                    }
                    Label {
                        text: step.phase === "ready" ? qsTr("Ready to play") : qsTr("%1 percent").arg(Math.floor(Setup.firstProgress * 100))
                        role: "title"
                        tabular: true
                    }
                }
                ProgressBar {
                    width: parent.width
                    height: 6
                    value: Setup.firstProgress
                    tone: step.phase === "ready" ? Theme.positive : Theme.accent
                }
                Label {
                    width: parent.width
                    text: Setup.firstDetail
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }

            Flow {
                anchors.bottom: parent.bottom
                width: parent.width - undo.width - 12
                spacing: 14

                Repeater {
                    model: Setup.firstParts

                    Row {
                        id: part
                        required property var modelData
                        spacing: 6

                        Item {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 14
                            height: 14

                            Spinner {
                                anchors.centerIn: parent
                                size: 12
                                visible: part.modelData.state === "active"
                                running: visible
                            }
                            Icon {
                                anchors.centerIn: parent
                                visible: part.modelData.state !== "active"
                                name: part.modelData.state === "done" ? "check" : "circle"
                                size: part.modelData.state === "done" ? 13 : 7
                                color: part.modelData.state === "done" ? Theme.positive : Theme.textDisabled
                            }
                        }
                        Label {
                            text: part.modelData.label
                            role: "small"
                            color: part.modelData.state === "pending" ? Theme.textDim : Theme.textMuted
                        }
                    }
                }
            }
            Button {
                id: undo
                objectName: "chooseAgain"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: -6
                variant: "ghost"
                size: "sm"
                text: qsTr("Choose something else")
                onClicked: Setup.cancelFirst()
            }
        }
    }
}


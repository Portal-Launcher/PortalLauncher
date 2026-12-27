import QtQuick
import Portal
import Portal.Backend
import Portal.Skin

// The figure on its floor: the largest thing on the page. It poses, turns
// under the pointer, and can take the whole page for itself.
Item {
    id: stage

    property url skinFile
    property url capeFile
    property bool slim: false
    property string title
    property bool worn: false
    property bool busy: false          // the account's skin is still on its way
    property bool looking: false       // the pointer is near enough for the head to follow
    property bool wide: false          // the stage has the page to itself

    property string pose: "idle"
    property bool turntable: false
    property bool showHat: true
    property bool showJacket: true
    property bool showSleeves: true
    property bool showPants: true
    property bool showCape: true
    property bool showElytra: false
    property bool spreadWings: false
    property bool hinted: false        // the drag hint has done its job
    property bool compact: false

    signal wideRequested(bool on)
    signal photoRequested(int size, string shape, string how)

    readonly property alias view: figure
    readonly property bool awake: Window.active
    readonly property bool hasCape: capeFile.toString().length > 0
    readonly property int hiddenLayers: (showHat ? 0 : 1) + (showJacket ? 0 : 1) + (showSleeves ? 0 : 1) + (showPants ? 0 : 1)
                                        + (hasCape && !showCape && !showElytra ? 1 : 0)
    // The poses that do not fit beside the first four live in a menu, unless there is room for all of them.
    readonly property var mainPoses: [
        { value: "idle", label: qsTr("Idle"), tip: qsTr("Stand and breathe") },
        { value: "walk", label: qsTr("Walk") },
        { value: "run", label: qsTr("Run") },
        { value: "wave", label: qsTr("Wave") }
    ]
    readonly property var morePoses: [
        { value: "look", label: qsTr("Look around") },
        { value: "crouch", label: qsTr("Crouch") },
        { value: "sit", label: qsTr("Sit") },
        { value: "swim", label: qsTr("Swim") },
        { value: "fly", label: qsTr("Fly"), tip: qsTr("With an elytra, spread") }
    ]
    readonly property bool roomy: width >= 760
    readonly property bool extraPose: morePoses.some(p => p.value === pose)

    // A short wave, used to say that a skin went through.
    function greet() {
        if (Theme.reduceMotion)
            return
        greeting.restart()
    }

    // The right stick turns the figure, the way a drag does, while the keyboard is on the stage or its tools.
    function padScroll(x, y) {
        figure.turnBy(x * 3, -y * 1.5)
        stage.hinted = true
        return true
    }

    activeFocusOnTab: true
    Accessible.role: Accessible.Graphic
    Accessible.name: title.length > 0 ? qsTr("3D preview of %1").arg(title) : qsTr("3D preview")
    Accessible.description: qsTr("Arrow keys turn the model, plus and minus zoom, Home resets the view, F shows it on the full page.")

    // The controller's arrows come to the stage itself first (see PadNav): it holds its own tools,
    // which moving between controls never steps into from the stage.
    property bool padArrows: true

    Keys.onPressed: event => {
        // With a controller the stick turns the figure, so the arrows stay free to move on: Up to the
        // tools along the top, Down to the poses, Left and Right out of the stage.
        if (Pad.active) {
            const arrow = event.key === Qt.Key_Up || event.key === Qt.Key_Down || event.key === Qt.Key_Left || event.key === Qt.Key_Right
            // From one of the tools the arrows go on to the next one.
            if (arrow && stage.Window.activeFocusItem !== stage)
                return
            if (event.key === Qt.Key_Up) {
                photoButton.forceActiveFocus(Qt.TabFocusReason)
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Down) {
                poses.forceActiveFocus(Qt.TabFocusReason)
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right)
                return
        }
        switch (event.key) {
        case Qt.Key_Left: figure.turnBy(-20, 0); break
        case Qt.Key_Right: figure.turnBy(20, 0); break
        case Qt.Key_Up: figure.turnBy(0, 8); break
        case Qt.Key_Down: figure.turnBy(0, -8); break
        case Qt.Key_Plus: case Qt.Key_Equal: figure.zoomBy(1.2); break
        case Qt.Key_Minus: figure.zoomBy(1 / 1.2); break
        case Qt.Key_Home: figure.resetView(); break
        case Qt.Key_F: stage.wideRequested(!stage.wide); break
        case Qt.Key_Escape:
            if (!stage.wide)
                return
            stage.wideRequested(false)
            break
        default: return
        }
        stage.hinted = true
        event.accepted = true
    }

    Timer {
        id: greeting
        interval: 1700
    }
    // The wave belongs to the skin that was just put on, not to whatever is picked next.
    onSkinFileChanged: greeting.stop()

    Rectangle {
        id: well
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.sunken
    }

    // The place the figure stands in, far enough behind it to be out of focus: a small picture drawn
    // large. It sinks into the well before the ground begins, so the light on the figure stays its own.
    Image {
        id: place
        anchors.fill: parent
        anchors.margins: 1
        source: Scenes.picture(Scenes.names.indexOf("amethyst-cave"))
        sourceSize: Qt.size(320, 180)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        smooth: true
        opacity: status === Image.Ready ? (Theme.dark ? 0.55 : 0.4) : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
    }
    Rectangle {
        anchors.fill: place
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.sunken, 0.7) }
            GradientStop { position: 0.22; color: Theme.alpha(Theme.sunken, 0.15) }
            GradientStop { position: 0.45; color: Theme.alpha(Theme.sunken, 0.3) }
            GradientStop { position: 0.68; color: Theme.sunken }
        }
    }

    SkinView {
        id: figure
        objectName: "wardrobeFigure"
        anchors.fill: parent
        anchors.margins: 1
        source: stage.skinFile
        capeSource: stage.capeFile
        slim: stage.slim
        pose: greeting.running ? "wave" : stage.pose
        // Nothing moves while the launcher is in the background, so a running game keeps the GPU to itself.
        turntable: stage.turntable && stage.awake
        paused: Theme.reduceMotion || !stage.awake
        // Motion stops a few seconds after the pointer leaves and eases back when somebody returns.
        restAfter: 2500
        attended: (over.hovered || Pad.within(stage)) && stage.awake
        interactive: true
        stage: true
        // The cave is lit from the right, so the figure is too.
        keyRight: true
        // The bar at the bottom and the tools at the top sit on the picture; the figure is framed between them.
        insetTop: stage.compact ? 30 : 46
        insetBottom: stage.compact ? 58 : 76
        yaw: 28
        pitch: 9
        homeYaw: 28
        homePitch: 9
        maximumZoom: 4
        showHat: stage.showHat
        showJacket: stage.showJacket
        showSleeves: stage.showSleeves
        showPants: stage.showPants
        showCape: stage.showCape
        showElytra: stage.showElytra
        elytraSpread: stage.spreadWings
        wingColor: Theme.mix(Theme.textDim, Theme.inkPale, Theme.dark ? 0.2 : 0.3)
        // The ground is lit by the figure's own light and falls away into the well behind it. Only colours go into
        // mix(): the ones in Theme.series are words, and with one of those there was no ground at all.
        floorColor: Theme.dark ? Theme.mix(Theme.pressed, Theme.accent, 0.03) : Theme.surface
        shadowColor: Theme.alpha(Theme.obsidian, Theme.dark ? 0.72 : 0.34)
        rimColor: Theme.dark ? Theme.mix(Theme.text, Theme.accent, 0.35) : Theme.surface
        glowColor: Theme.mix(Theme.onArt, Theme.accent, 0.35)
        // Pale enough for the stage lights to catch, so the stand-in reads as a figure and not a hole,
        // and cut from the accent so an empty stage is still Portal's and not a grey dummy.
        placeholderColor: Theme.dark ? Theme.mix(Theme.mix(Theme.raised, Theme.text, 0.22), Theme.accent, 0.34)
                                     : Theme.mix(Theme.mix(Theme.pressed, Theme.textDim, 0.25), Theme.accent, 0.3)
        fadeDuration: Theme.reduceMotion ? 0 : 440
        lookEnabled: stage.looking
        onDraggingChanged: if (dragging) stage.hinted = true

        HoverHandler {
            id: over
            cursorShape: figure.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        }
    }

    // The light stands on the figure: toward whoever looks, the ground goes dark, and the poses are read on it.
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 1
        height: parent.height * 0.3
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.sunken, 0) }
            GradientStop { position: 0.45; color: Theme.alpha(Theme.sunken, Theme.dark ? 0.3 : 0.1) }
            GradientStop { position: 1; color: Theme.alpha(Theme.sunken, Theme.dark ? 0.82 : 0.4) }
        }
    }

    // The figure's picture is square at the corners; this trims it to the panel's and draws the hairline.
    Rectangle {
        anchors.fill: parent
        anchors.margins: -6
        radius: Theme.radiusLg + 6
        color: "transparent"
        border.width: 6
        border.color: Theme.window
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: Theme.line

        // Only Tab ever lands here, so the ring never shows for a click.
        FocusRing {
            visible: stage.activeFocus
            ringRadius: Theme.radiusLg
        }
    }

    // Top left: what this is, while that is not obvious.
    Row {
        x: 16
        y: 16
        spacing: 8

        StatusPill {
            visible: stage.worn && !stage.busy
            text: qsTr("Wearing")
            iconName: "check"
            tone: Theme.onArt
        }
        Row {
            visible: stage.busy
            spacing: 8
            height: 22

            Spinner {
                size: 14
                running: stage.busy
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: qsTr("Getting your skin from Minecraft")
                role: "small"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Row {
            visible: figure.status === SkinView.Failed && !stage.busy
            spacing: 6
            height: 22

            Icon {
                name: "circle-alert"
                size: 14
                color: Theme.danger
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: qsTr("This skin's file could not be read")
                role: "small"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    Row {
        id: toolRow
        anchors.right: parent.right
        anchors.rightMargin: 10
        y: 10
        spacing: 2

        IconButton {
            id: photoButton
            objectName: "stagePhotoButton"
            iconName: "camera"
            tip: qsTr("Take a photo")
            onClicked: photoMenu.popup(photoButton, photoButton.width - 240, photoButton.height + 6)

            Menu {
                id: photoMenu

                MenuItem {
                    objectName: "photoCopy"
                    text: qsTr("Copy to the clipboard")
                    iconName: "clipboard-copy"
                    onTriggered: stage.photoRequested(1024, "square", "copy")
                }
                MenuSeparator {}
                MenuItem {
                    objectName: "photoSave1024"
                    text: qsTr("Save a PNG, 1024 square")
                    iconName: "image-down"
                    onTriggered: stage.photoRequested(1024, "square", "save")
                }
                MenuItem {
                    text: qsTr("Save a PNG, 2048 square")
                    iconName: "image-down"
                    onTriggered: stage.photoRequested(2048, "square", "save")
                }
                MenuItem {
                    text: qsTr("Save a PNG, 1536 by 2048 portrait")
                    iconName: "image-down"
                    onTriggered: stage.photoRequested(2048, "portrait", "save")
                }
                MenuItem {
                    text: qsTr("Save a PNG, 512 square")
                    iconName: "image-down"
                    onTriggered: stage.photoRequested(512, "square", "save")
                }
            }
        }
        IconButton {
            id: layersButton
            objectName: "stageLayersButton"
            iconName: "layers"
            active: layers.opened || stage.hiddenLayers > 0 || stage.showElytra
            tip: qsTr("Layers")
            onClicked: layers.opened ? layers.close() : layers.open()

            StageLayers {
                id: layers
                owner: stage
                // Against the edge of the stage, so it covers as little of the figure as it can.
                x: toolRow.width - layersButton.x - width
                y: layersButton.height + 6
            }
        }
        IconButton {
            objectName: "stageResetButton"
            iconName: "rotate-ccw"
            tip: qsTr("Reset the view")
            onClicked: figure.resetView()
        }
        IconButton {
            objectName: "stageWideButton"
            iconName: stage.wide ? "minimize-2" : "maximize-2"
            active: stage.wide
            tip: stage.wide ? qsTr("Back to the wardrobe") : qsTr("Show on the full page")
            shortcut: stage.wide ? "Esc" : "F"
            onClicked: stage.wideRequested(!stage.wide)
        }
    }

    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: bar.top
        anchors.bottomMargin: 10
        text: qsTr("Drag to turn. Scroll to zoom.")
        role: "small"
        color: Theme.textDim
        // Words about a mouse say nothing to somebody holding a controller.
        opacity: stage.hinted || stage.busy || stage.compact || Pad.active ? 0 : 1
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
    }

    Row {
        id: bar
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: stage.compact ? 10 : 16
        spacing: 6

        Segmented {
            id: poses
            objectName: "stagePoses"
            value: stage.pose
            // Short of room, a pose picked from the menu takes a place of its own at the end so it can show as the one in use.
            options: stage.roomy ? stage.mainPoses.concat(stage.morePoses)
                     : stage.extraPose ? stage.mainPoses.concat(stage.morePoses.filter(p => p.value === stage.pose)) : stage.mainPoses
            onPicked: v => {
                stage.pose = v
                value = Qt.binding(() => stage.pose)
            }
        }
        Button {
            id: moreButton
            objectName: "stageMorePoses"
            visible: !stage.roomy
            variant: "ghost"
            iconName: "chevron-up"
            text: stage.width >= 470 || !stage.extraPose ? qsTr("More") : ""
            tip: qsTr("More poses")
            onClicked: poseMenu.popup(moreButton, 0, -poseMenu.implicitHeight - 6)

            // Written out instead of repeated: a Repeater's items are made beside the menu's own
            // and Qt complained when it tried to stack them there.
            Menu {
                id: poseMenu

                MenuItem {
                    objectName: "pose-look"
                    text: stage.morePoses[0].label
                    iconName: stage.pose === "look" ? "check" : ""
                    onTriggered: stage.pose = "look"
                }
                MenuItem {
                    objectName: "pose-crouch"
                    text: stage.morePoses[1].label
                    iconName: stage.pose === "crouch" ? "check" : ""
                    onTriggered: stage.pose = "crouch"
                }
                MenuItem {
                    objectName: "pose-sit"
                    text: stage.morePoses[2].label
                    iconName: stage.pose === "sit" ? "check" : ""
                    onTriggered: stage.pose = "sit"
                }
                MenuItem {
                    objectName: "pose-swim"
                    text: stage.morePoses[3].label
                    iconName: stage.pose === "swim" ? "check" : ""
                    onTriggered: stage.pose = "swim"
                }
                MenuItem {
                    objectName: "pose-fly"
                    text: stage.morePoses[4].label
                    iconName: stage.pose === "fly" ? "check" : ""
                    onTriggered: stage.pose = "fly"
                }
            }
        }
        IconButton {
            objectName: "stageTurntable"
            iconName: "rotate-3d"
            active: stage.turntable
            tip: stage.turntable ? qsTr("Stop turning") : qsTr("Turn slowly")
            onClicked: {
                stage.turntable = !stage.turntable
                stage.hinted = true
            }
        }
    }
}

import QtQuick
import Portal
import Portal.Backend
import Portal.Skin

// The figure on its pedestal, with the controls that pose it and turn it.
Item {
    id: stage

    property url skinFile
    property url capeFile
    property bool slim: false
    property string title
    property bool worn: false
    property bool busy: false          // the account's skin is still on its way
    property bool looking: false       // the pointer is somewhere the head can follow

    property string pose: "idle"
    property bool turntable: false
    property bool showHat: true
    property bool showJacket: true
    property bool showSleeves: true
    property bool showPants: true
    property bool showCape: true
    property bool showElytra: false
    property bool hinted: false        // the drag hint has done its job
    property bool compact: false

    readonly property alias view: figure
    readonly property bool awake: Window.active
    readonly property bool hasCape: capeFile.toString().length > 0
    readonly property int hiddenLayers: (showHat ? 0 : 1) + (showJacket ? 0 : 1) + (showSleeves ? 0 : 1) + (showPants ? 0 : 1)
                                        + (hasCape && !showCape && !showElytra ? 1 : 0)

    // A short wave, used to say that a skin went through.
    function greet() {
        if (Theme.reduceMotion)
            return
        greeting.restart()
    }

    activeFocusOnTab: true
    Accessible.role: Accessible.Graphic
    Accessible.name: title.length > 0 ? qsTr("3D preview of %1").arg(title) : qsTr("3D preview")
    Accessible.description: qsTr("Arrow keys turn the figure, plus and minus zoom, Home resets the view.")

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Left: figure.turnBy(-20, 0); break
        case Qt.Key_Right: figure.turnBy(20, 0); break
        case Qt.Key_Up: figure.turnBy(0, -8); break
        case Qt.Key_Down: figure.turnBy(0, 8); break
        case Qt.Key_Plus: case Qt.Key_Equal: figure.zoomBy(1.2); break
        case Qt.Key_Minus: figure.zoomBy(1 / 1.2); break
        case Qt.Key_Home: figure.resetView(); break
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
        border.width: 1
        border.color: Theme.line

        // Only Tab ever lands here, so the ring never shows for a click.
        FocusRing {
            visible: stage.activeFocus
            ringRadius: Theme.radiusLg
        }
    }

    SkinView {
        id: figure
        objectName: "wardrobeFigure"
        anchors.fill: parent
        anchors.topMargin: 6
        anchors.bottomMargin: stage.compact ? 54 : 72
        source: stage.skinFile
        capeSource: stage.capeFile
        slim: stage.slim
        pose: greeting.running ? "wave" : stage.pose
        // Nothing moves while the launcher is in the background, so a running game keeps the GPU to itself.
        turntable: stage.turntable && stage.awake
        paused: Theme.reduceMotion || !stage.awake
        // The breathing stops a few seconds after the last touch and eases back when somebody returns.
        restAfter: 2000
        interactive: true
        floor: true
        yaw: 28
        pitch: 9
        homeYaw: 28
        homePitch: 9
        showHat: stage.showHat
        showJacket: stage.showJacket
        showSleeves: stage.showSleeves
        showPants: stage.showPants
        showCape: stage.showCape
        showElytra: stage.showElytra
        floorColor: Theme.raised
        floorSideColor: Theme.dark ? Theme.surface : Theme.pressed
        floorLineColor: Theme.lineStrong
        shadowColor: Qt.rgba(0, 0, 0, Theme.dark ? 0.62 : 0.26)
        rimColor: Theme.dark ? Theme.mix(Theme.text, Theme.accent, 0.35) : Theme.surface
        placeholderColor: Theme.hover
        fadeDuration: Theme.reduceMotion ? 0 : 160
        lookEnabled: stage.looking
        onDraggingChanged: if (dragging) stage.hinted = true

        HoverHandler {
            cursorShape: figure.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            onPointChanged: figure.poke()
        }
    }

    // Top left: what this is, while that is not obvious.
    Row {
        x: 14
        y: 14
        spacing: 8

        StatusPill {
            visible: stage.worn && !stage.busy
            text: qsTr("Wearing")
            iconName: "check"
            tone: "#ffffff"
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
            id: layersButton
            objectName: "stageLayersButton"
            iconName: "layers"
            active: layers.opened || stage.hiddenLayers > 0 || stage.showElytra
            tip: layers.opened ? "" : qsTr("Layers")
            onClicked: layers.opened ? layers.close() : layers.open()

            StageLayers {
                id: layers
                owner: stage
                // Opens beside the stage, not over the figure it is changing.
                x: toolRow.width + toolRow.anchors.rightMargin + 8
                y: -4
            }
        }
        IconButton {
            objectName: "stageResetButton"
            iconName: "rotate-ccw"
            tip: qsTr("Reset the view")
            onClicked: figure.resetView()
        }
    }

    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: bar.top
        anchors.bottomMargin: 8
        text: qsTr("Drag to turn. Scroll to zoom.")
        role: "small"
        color: Theme.textDim
        opacity: stage.hinted || stage.busy || stage.compact ? 0 : 1
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
    }

    Row {
        id: bar
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 12
        spacing: 6

        Segmented {
            id: poses
            objectName: "stagePoses"
            value: stage.pose
            options: [
                { value: "idle", label: qsTr("Idle"), tip: qsTr("Stand and breathe") },
                { value: "walk", label: qsTr("Walk") },
                { value: "run", label: qsTr("Run") },
                { value: "wave", label: qsTr("Wave") }
            ]
            onPicked: v => {
                stage.pose = v
                value = Qt.binding(() => stage.pose)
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

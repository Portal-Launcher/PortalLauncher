import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// First run. Covers the shell until setup is finished or skipped, then opens
// like a portal onto it. A new user walks seven short steps; someone whose
// instances and accounts are already here gets a single screen.
FocusScope {
    id: flow

    objectName: "onboardingFlow"

    readonly property bool returning: Setup.variant === "returning"
    readonly property var steps: returning ? ["returning"] : ["welcome", "signin", "import", "appearance", "performance", "first", "done"]
    readonly property var sources: ({
        "welcome": "WelcomeStep.qml",
        "signin": "SignInStep.qml",
        "import": "ImportStep.qml",
        "appearance": "AppearanceStep.qml",
        "performance": "PerformanceStep.qml",
        "first": "FirstInstanceStep.qml",
        "done": "DoneStep.qml",
        "returning": "ReturningStep.qml"
    })
    readonly property var stepNames: ({
        "welcome": qsTr("Welcome"),
        "signin": qsTr("Sign in"),
        "import": qsTr("Bring your things"),
        "appearance": qsTr("Make it yours"),
        "performance": qsTr("Performance"),
        "first": qsTr("First instance"),
        "done": qsTr("Done"),
        "returning": qsTr("Welcome back")
    })

    property int index: 0
    property int direction: 1
    property Item current: null
    property bool keyboardDriven: false     // the last move was made with Enter, so show focus on arrival
    property bool leaving: false            // on the way out; input only hurries it along
    property bool opening: false            // the portal transition is on screen
    property string scene: steps[0]         // which step the portal is laid out for

    readonly property string step: steps[Math.min(index, steps.length - 1)]
    readonly property bool cinematic: step === "welcome" || step === "done" || step === "returning"
    readonly property bool compact: height < 720
    readonly property real column: Math.min(1000, width - 56)
    readonly property alias portal: vortex

    // How tall the text under the portal is on the welcome and done screens,
    // reported by those steps. The portal and its text are centered as one block.
    property real welcomeText: 190
    property real doneText: 300

    function stackedCenter(text) {
        const gap = compact ? 2 : 10
        const total = vortex.frameHeight + gap + text
        return Math.round(Math.max(0, (height - total) / 2) + vortex.frameHeight / 2)
    }

    // Where sparks must not drift: the top strip, the Back button and whatever
    // the current step prints over the portal.
    readonly property var keepRects: {
        const out = [Qt.rect(0, 0, width, 52)]
        if (index > 0)
            out.push(Qt.rect(footer.x - 12, footer.y - 12, 150, footer.height + 24))
        const mine = current && current.keepClear ? current.keepClear : []
        for (let i = 0; i < mine.length && out.length < 4; i++)
            out.push(mine[i])
        return out
    }

    onStepChanged: if (cinematic) scene = step

    function next() {
        if (leaving)
            return
        if (index >= steps.length - 1) {
            leave(false)
            return
        }
        direction = 1
        index++
    }

    function back() {
        if (leaving || index === 0)
            return
        direction = -1
        index--
    }

    function primary() {
        if (leaving || !current)
            return
        if (typeof current.primary === "function")
            current.primary()
        else
            next()
    }

    function secondary() {
        if (!leaving && current && typeof current.secondary === "function")
            current.secondary()
    }

    // Ends setup. The portal opens when it is on screen and motion is allowed;
    // otherwise the shell fades in.
    function leave(plain) {
        if (leaving)
            return
        leaving = true
        if (plain || Theme.reduceMotion || !cinematic) {
            fade.start()
            return
        }
        const dx = Math.max(vortex.centerX, width - vortex.centerX)
        const dy = Math.max(vortex.centerY, height - vortex.centerY)
        portalOpen.reach = Math.max(46, 1.15 * Math.sqrt(dx * dx + dy * dy) / (vortex.cell * portalOpen.zoomTo))
        opening = true
        portalOpen.start()
    }

    function hurry() {
        portalOpen.stop()
        fade.stop()
        Setup.finish()
    }

    function askToSkip() {
        if (returning)
            leave(false)
        else
            skipDialog.open()
    }

    // Ctrl+K on the last screen opens the real palette; setup steps aside for it.
    function paletteOpened() {
        if (step === "done" || step === "returning")
            leave(false)
    }

    // Scripted runs of the lab.
    function lab(c) {
        if (c.scan !== undefined)
            Setup.fakeScan = c.scan
        if (c.speed !== undefined)
            Setup.fakeSpeed = c.speed
        if (c.outcome !== undefined)
            Setup.fakeSignInOutcome = c.outcome
        if (c.step !== undefined && steps.indexOf(c.step) >= 0) {
            direction = 1
            index = steps.indexOf(c.step)
        }
        if (c.signin !== undefined)
            Setup.fakeSignInState(c.signin)
        if (c.act === "primary")
            primary()
        else if (c.act === "secondary")
            secondary()
        else if (c.act === "leave")
            leave(false)
        else if (c.act === "skip")
            askToSkip()
        if (c.prop !== undefined && current)
            current[c.prop] = c.value
    }

    Keys.onPressed: event => {
        if (flow.leaving) {
            flow.hurry()
            event.accepted = true
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            flow.keyboardDriven = true
            flow.primary()
            event.accepted = true
        } else if (event.key === Qt.Key_Escape) {
            flow.askToSkip()
            event.accepted = true
        }
    }

    // The shell's shortcuts are still registered under this layer. Claiming the
    // same keys here makes each press ambiguous, so neither side acts on it.
    Shortcut {
        sequences: ["Ctrl+P", "Ctrl+1", "Ctrl+2", "Ctrl+3", "Ctrl+4", "Ctrl+5", "Ctrl+,", "Ctrl+B", "Alt+Left", "Back", "Alt+Right", "Forward", "Ctrl+N", "Ctrl+F"]
    }
    Shortcut {
        sequence: "Ctrl+K"
        enabled: flow.step !== "done" && flow.step !== "returning"
    }

    // Nothing reaches the shell while setup is up.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: wheel => wheel.accepted = true
        onPressed: flow.keyboardDriven = false
    }

    HoverHandler {
        id: pointer
        enabled: vortex.visible && !Theme.reduceMotion
        onPointChanged: {
            const span = flow.height * 0.6
            vortex.aimX = Math.max(-1, Math.min(1, (point.position.x - vortex.centerX) / span))
            vortex.aimY = Math.max(-1, Math.min(1, (point.position.y - vortex.centerY) / span))
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.sunken
        visible: !flow.opening
    }

    PortalVortex {
        id: vortex
        anchors.fill: parent
        visible: opacity > 0
        opacity: flow.cinematic || flow.opening ? 1 : 0
        covering: flow.opening
        cell: flow.scene === "welcome" ? Math.max(4, Math.round(flow.height / 133))
            : flow.scene === "returning" ? Math.max(3, Math.round(Math.min(flow.height / 150, flow.width / 250)))
            : Math.max(3, Math.round(flow.height / 215))
        centerX: flow.scene === "returning" ? Math.round(flow.width * 0.26) : Math.round(flow.width / 2)
        centerY: flow.scene === "welcome" ? flow.stackedCenter(flow.welcomeText)
            : flow.scene === "returning" ? Math.round(flow.height * 0.5)
            : flow.stackedCenter(flow.doneText)
        keepClear: flow.keepRects

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
    }

    Item {
        id: content
        anchors.fill: parent

        Repeater {
            model: flow.steps

            Loader {
                id: slot

                required property string modelData
                required property int index
                readonly property bool shown: flow.index === index
                // The steps on either side are built ahead of time, a piece per
                // frame while nothing else is moving, so a step opens at once.
                readonly property bool near: Math.abs(flow.index - index) <= 1

                anchors.fill: parent
                opacity: 0
                visible: shown || opacity > 0
                active: near
                asynchronous: !shown

                function show() {
                    leaveSlot.stop()
                    if (status === Loader.Ready)
                        arrive()
                }

                function arrive() {
                    flow.current = item
                    enterSlot.restart()
                    item.forceActiveFocus()
                    if (typeof item.arrived === "function")
                        item.arrived()
                }

                onLoaded: if (shown) arrive()
                onShownChanged: {
                    if (shown) {
                        show()
                    } else {
                        enterSlot.stop()
                        leaveSlot.restart()
                    }
                }
                Component.onCompleted: setSource(flow.sources[modelData], { host: flow })

                transform: Translate { id: shift }

                ParallelAnimation {
                    id: enterSlot
                    NumberAnimation { target: slot; property: "opacity"; from: 0; to: 1; duration: Theme.normal }
                    NumberAnimation { target: shift; property: "x"; from: 32 * flow.direction; to: 0; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
                ParallelAnimation {
                    id: leaveSlot
                    NumberAnimation { target: slot; property: "opacity"; to: 0; duration: Theme.fast }
                    NumberAnimation { target: shift; property: "x"; to: -20 * flow.direction; duration: Theme.fast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.exit }
                }
            }
        }

        // Top strip: brand, where you are, the way out, and the window buttons.
        Item {
            id: chrome
            width: parent.width
            height: 52

            DragHandler {
                target: null
                onActiveChanged: if (active && flow.Window.window) flow.Window.window.startSystemMove()
            }

            // Same place and size as the sidebar's brand, so it does not move
            // when the shell appears behind it.
            Item {
                opacity: flow.step === "welcome" ? 0 : 1
                visible: opacity > 0

                Behavior on opacity {
                    NumberAnimation { duration: Theme.normal }
                }

                Image {
                    x: 16
                    y: 14
                    width: 32
                    height: 32
                    source: "../images/logo-128.png"
                    sourceSize: Qt.size(64, 64)
                    mipmap: true
                }
                Label {
                    x: 58
                    y: 31 - height / 2
                    text: "Portal"
                    role: "display"
                    font.pixelSize: 22
                    font.letterSpacing: 1.2
                }
            }

            Row {
                id: rail
                visible: flow.steps.length > 1
                anchors.centerIn: parent
                spacing: 6

                Accessible.role: Accessible.ProgressBar
                Accessible.name: qsTr("Step %1 of %2: %3").arg(flow.index + 1).arg(flow.steps.length).arg(flow.stepNames[flow.step])

                Repeater {
                    model: flow.steps

                    Rectangle {
                        required property int index
                        width: index === flow.index ? 36 : 14
                        height: 4
                        radius: 2
                        color: index === flow.index ? Theme.accent : index < flow.index ? Theme.accentLine : Theme.pressed

                        Behavior on width {
                            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                        }
                        Behavior on color {
                            ColorAnimation { duration: Theme.normal }
                        }
                    }
                }
            }

            Row {
                anchors.right: parent.right
                height: parent.height

                Item {
                    visible: !flow.returning
                    width: skipButton.width + 16
                    height: parent.height

                    Button {
                        id: skipButton
                        objectName: "skipSetup"
                        anchors.verticalCenter: parent.verticalCenter
                        variant: "ghost"
                        size: "sm"
                        text: qsTr("Skip setup")
                        tip: qsTr("Use the defaults and open Portal")
                        onClicked: flow.askToSkip()
                    }
                }

                Repeater {
                    model: App.customChrome ? [
                        { icon: "minus", tip: qsTr("Minimize"), act: "min" },
                        { icon: "square", tip: qsTr("Maximize"), act: "max" },
                        { icon: "x", tip: qsTr("Close"), act: "close" }
                    ] : []

                    T.Button {
                        id: windowButton

                        required property var modelData

                        width: 46
                        height: chrome.height
                        hoverEnabled: true
                        focusPolicy: Qt.NoFocus

                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.tip

                        background: Rectangle {
                            color: windowButton.modelData.act === "close" ? (windowButton.down ? "#b3202e" : windowButton.hovered ? "#e5283a" : "transparent") : windowButton.down ? Theme.pressed : windowButton.hovered ? Theme.hover : "transparent"
                        }
                        contentItem: Item {
                            Icon {
                                anchors.centerIn: parent
                                name: windowButton.modelData.icon
                                size: windowButton.modelData.act === "max" ? 11 : 15
                                color: windowButton.hovered ? (windowButton.modelData.act === "close" ? "#ffffff" : Theme.text) : Theme.textMuted
                            }
                        }
                        onClicked: {
                            const w = flow.Window.window
                            if (!w)
                                return
                            if (modelData.act === "min")
                                w.showMinimized()
                            else if (modelData.act === "max")
                                w.visibility === Window.Maximized ? w.showNormal() : w.showMaximized()
                            else
                                w.close()
                        }
                    }
                }
            }
        }

        // Bottom strip: back on the left, the step's way forward on the right.
        Item {
            id: footer
            x: Math.round((parent.width - flow.column) / 2)
            width: flow.column
            height: 42
            anchors.bottom: parent.bottom
            anchors.bottomMargin: flow.compact ? 20 : 28

            Button {
                objectName: "setupBack"
                anchors.verticalCenter: parent.verticalCenter
                visible: flow.index > 0
                variant: "ghost"
                iconName: "arrow-left"
                text: qsTr("Back")
                onClicked: flow.back()
            }

            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                visible: flow.current !== null && flow.current.footer

                SetupKeyHint {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: primaryButton.visible && primaryButton.enabled
                    keys: [qsTr("Enter")]
                }
                Item {
                    width: 2
                    height: 1
                }
                Button {
                    objectName: "setupSecondary"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: flow.current !== null && flow.current.secondaryLabel.length > 0
                    size: "lg"
                    text: flow.current ? flow.current.secondaryLabel : ""
                    onClicked: flow.secondary()
                }
                Button {
                    id: primaryButton
                    objectName: "setupPrimary"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: flow.current !== null && flow.current.primaryShown
                    enabled: flow.current !== null && flow.current.primaryEnabled
                    variant: "primary"
                    size: "lg"
                    text: flow.current ? flow.current.primaryLabel : ""
                    iconName: flow.current ? flow.current.primaryIcon : ""
                    onClicked: flow.primary()
                }
            }
        }
    }

    // While the portal opens, any click hurries it along.
    MouseArea {
        anchors.fill: parent
        visible: flow.leaving
        acceptedButtons: Qt.AllButtons
        onPressed: flow.hurry()
    }

    Dialog {
        id: skipDialog
        title: qsTr("Skip the rest of setup?")
        subtitle: qsTr("Portal opens with what it has decided so far. Signing in, bringing instances over and everything else here can be done later from Settings.")
        actions: [
            Button {
                text: qsTr("Keep going")
                onClicked: skipDialog.close()
            },
            Button {
                id: confirmSkip
                objectName: "confirmSkip"
                variant: "primary"
                text: qsTr("Skip setup")
                focus: true
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: {
                    skipDialog.close()
                    flow.leave(true)
                }
            }
        ]
        onOpened: confirmSkip.forceActiveFocus()
        onClosed: if (flow.current) flow.current.forceActiveFocus()
    }

    // The way out. The portal grows toward you while its eye opens onto the
    // shell: the art pixels get bigger, the ragged lip passes the window's
    // corners, and by then everything left on screen is the app.
    ParallelAnimation {
        id: portalOpen

        property real zoomTo: 5
        property real reach: 50

        UniformAnimator { target: vortex.effect; uniform: "zoom"; from: 1; to: portalOpen.zoomTo; duration: 700; easing.type: Easing.InCubic }
        UniformAnimator { target: vortex.effect; uniform: "open"; from: 0; to: portalOpen.reach; duration: 700; easing.type: Easing.InOutQuad }
        UniformAnimator { target: vortex.effect; uniform: "veil"; from: 1; to: 0; duration: 700 }
        UniformAnimator { target: vortex.effect; uniform: "rush"; from: 0; to: 1.5; duration: 700; easing.type: Easing.InQuad }
        OpacityAnimator { target: content; from: 1; to: 0; duration: 130 }

        onFinished: Setup.finish()
    }

    NumberAnimation {
        id: fade
        target: flow
        property: "opacity"
        to: 0
        duration: 220
        onFinished: Setup.finish()
    }
}

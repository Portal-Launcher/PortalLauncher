import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// First run. Covers the shell until setup is finished or skipped, then opens
// like a portal onto it. A new user walks a few short steps; someone whose
// instances and accounts are already here gets a single screen.
//
// Keyboard focus stays in here: Tab and Shift+Tab cycle through this layer's
// own controls, and focus that something behind it takes is handed back.
FocusScope {
    id: flow

    objectName: "setupFlow"
    focus: true

    readonly property bool returning: Setup.variant === "returning"
    readonly property var steps: returning ? ["returning"] : ["welcome", "signin", "import", "appearance", "performance", "help", "account", "first", "done"]
    readonly property var sources: ({
        "welcome": "WelcomeStep.qml",
        "signin": "SignInStep.qml",
        "import": "ImportStep.qml",
        "appearance": "AppearanceStep.qml",
        "performance": "PerformanceStep.qml",
        "help": "HelpStep.qml",
        "account": "AccountStep.qml",
        "first": "FirstInstanceStep.qml",
        "done": "DoneStep.qml",
        "returning": "ReturningStep.qml"
    })
    readonly property var stepNames: ({
        "welcome": qsTr("Welcome"),
        "signin": qsTr("Sign in"),
        "import": qsTr("Import"),
        "appearance": qsTr("How Portal looks"),
        "performance": qsTr("Performance"),
        "help": qsTr("Help make Portal better"),
        "account": qsTr("From your other PC"),
        "first": qsTr("First instance"),
        "done": qsTr("Done"),
        "returning": qsTr("Welcome back")
    })

    // Where each step stands, see SetupBackdrop. The portal has the others to itself. One night goes by while
    // Portal is set up: evening, dusk, stars, the works lit from inside, and morning when there is something to play.
    readonly property var places: ({
        "signin": "village-evening",
        "import": "river-dusk",
        "appearance": "desert-night",
        "performance": "brass-works",
        "first": "autumn-morning"
    })

    property int index: 0
    property int direction: 1
    property Item current: null
    property bool keyboardDriven: false     // the last move was made with Enter, so show focus on arrival
    property bool leaving: false            // on the way out; input only hurries it along
    property bool opening: false            // the portal transition is on screen
    property string scene: steps[0]         // which step the portal is laid out for
    property Item lastStop: null            // the last control in here that had focus
    property bool holding: true             // focus is in here, so Tab is ours; false while a dropdown or dialog has it
    readonly property Item overlay: T.Overlay.overlay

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

    onStepChanged: {
        if (cinematic)
            scene = step
        if (step === "help")
            helpAsked = true
        if (step === "account")
            accountShown = true
    }

    // Asked once. With no Portal account nothing could be sent, and an account that has answered is not asked again;
    // what was answered on the way through can still be gone back to.
    property bool helpAsked: false
    // Only for somebody whose account has something from another PC; once seen it can be gone back to.
    readonly property bool optionsWait: OptionsFollow.state === "elsewhere" && !OptionsFollow.aside
    property bool accountShown: false
    // Something was fetched there, so there is a first instance already.
    property bool broughtSomething: false
    function skips(key) {
        if (key === "account")
            return !accountShown && Together.otherPacks.length === 0 && !optionsWait
        if (key === "first")
            return broughtSomething
        return key === "help" && !helpAsked && (!Together.available || !Together.enabled || Together.helpAnswer.length > 0)
    }

    function next() {
        if (leaving)
            return
        if (index >= steps.length - 1) {
            leave(false)
            return
        }
        direction = 1
        let to = index + 1
        while (to < steps.length - 1 && skips(steps[to]))
            to++
        index = to
    }

    function back() {
        if (leaving || index === 0)
            return
        // A tick taken away stays away, also for somebody who goes back and skips the rest from there.
        if (current && typeof current.keep === "function")
            current.keep()
        direction = -1
        let to = index - 1
        while (to > 0 && skips(steps[to]))
            to--
        index = to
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
        // A step with something ticked keeps it, also when the rest is skipped.
        if (current && typeof current.keep === "function")
            current.keep()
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
        // On the last screen there is nothing left to skip.
        if (returning || step === "done")
            leave(false)
        else
            skipDialog.open()
    }

    // Ctrl+K on the last screen opens the real palette; setup steps aside for it.
    function paletteOpened() {
        if (step === "done" || step === "returning")
            leave(false)
    }

    // Every control Tab can land on in this layer, in reading order: the step,
    // then the top strip, then the footer. Hidden and disabled ones are left out,
    // so a step changing or a button going grey never breaks the cycle.
    function tabStops() {
        const out = []
        const take = root => {
            if (!root)
                return
            const kids = root.children
            for (let i = 0; i < kids.length; i++) {
                const it = kids[i]
                if (!it.visible || !it.enabled || it.opacity === 0)
                    continue
                if (it.activeFocusOnTab)
                    out.push(it)
                take(it)
            }
        }
        take(current)
        take(chrome)
        take(footer)
        return out
    }

    // Tab from the last control goes to the first, Shift+Tab the other way.
    function tab(forward) {
        if (leaving) {
            hurry()
            return
        }
        keyboardDriven = true
        const stops = tabStops()
        if (stops.length === 0) {
            forceActiveFocus()
            return
        }
        const w = Window.window
        let at = -1
        for (let p = w ? w.activeFocusItem : null; p && at < 0; p = p.parent)
            at = stops.indexOf(p)
        const to = at < 0 ? (forward ? 0 : stops.length - 1) : (at + (forward ? 1 : stops.length - 1)) % stops.length
        stops[to].forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }

    function owns(item) {
        for (let p = item; p; p = p.parent) {
            if (p === flow)
                return true
        }
        return false
    }

    // A dialog or a dropdown list sits in the window's overlay, outside this layer.
    function inOverlay(item) {
        for (let p = item; p && overlay; p = p.parent) {
            if (p === overlay)
                return true
        }
        return false
    }

    // Focus goes back to where it was in here, or to the step.
    function reclaim() {
        const back = lastStop && lastStop.visible && lastStop.enabled && owns(lastStop) ? lastStop : (current || flow)
        back.forceActiveFocus(keyboardDriven ? Qt.TabFocusReason : Qt.OtherFocusReason)
    }

    // Something behind this layer (a page finishing its load, say) asked for focus.
    function focusMoved() {
        const w = Window.window
        const now = w ? w.activeFocusItem : null
        holding = !now || owns(now)
        if (!now)
            return
        if (owns(now)) {
            lastStop = now
            if (keyboardDriven && !leaving && (now === flow || now === current))
                Qt.callLater(settle)
        } else if (!inOverlay(now)) {
            reclaim()
        }
    }

    // Scripted runs: go to a step, press what the footer would, set a property of the step.
    function lab(c) {
        if (c.step !== undefined && steps.indexOf(c.step) >= 0) {
            direction = 1
            index = steps.indexOf(c.step)
        }
        if (c.act === "primary")
            primary()
        else if (c.act === "secondary")
            secondary()
        else if (c.act === "back")
            back()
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
            // Held down it would run through every step, past what is on by default, before anybody has read a word.
            if (event.isAutoRepeat) {
                event.accepted = true
                return
            }
            flow.keyboardDriven = true
            // Enter presses the button that has focus; anywhere else it is the step's way forward.
            const w = flow.Window.window
            const f = w ? w.activeFocusItem : null
            if (f && f.checkable === false && typeof f.clicked === "function" && flow.owns(f)) {
                f.clicked()
            } else if (Pad.active && f && f !== flow && f !== flow.current && f.activeFocusOnTab && flow.owns(f)) {
                // A on a controller means the control it is on: a switch, a tick or a list is
                // pressed the way the shell presses it, never the step's Continue behind it.
                event.accepted = false
                return
            } else {
                flow.primary()
            }
            event.accepted = true
        } else if (event.key === Qt.Key_Escape) {
            // B on a controller is Back, as everywhere else; on the first screen it asks to skip.
            if (Pad.active && flow.index > 0)
                flow.back()
            else
                flow.askToSkip()
            event.accepted = true
        }
    }

    // LB goes to the step before, like Back. RB does nothing: the way forward often starts
    // something (a sign-in, an import, the game), and that is pressed where it can be read.
    // Both are kept here, so nothing behind setup takes them.
    function padShoulder(step) {
        if (step < 0 && !leaving)
            back()
        return true
    }

    // A controller in hand means focus is shown on arrival, the way Enter and Tab show it.
    Connections {
        target: Pad
        function onActiveChanged() {
            if (!Pad.active)
                return
            flow.keyboardDriven = true
            flow.showFocus()
        }
    }

    // The control that has focus draws its ring: one that took focus quietly (a step's
    // default button) is given it again the way Tab gives it.
    function showFocus() {
        const w = Window.window
        const f = w ? w.activeFocusItem : null
        if (!f || f === flow || f === current || f.visualFocus !== false || !owns(f))
            return
        f.focus = false
        f.forceActiveFocus(Qt.TabFocusReason)
    }

    // Focus fell back onto the step or this layer itself: the control it was on went away
    // (a phase ended, a card faded out) or a step arrived with nothing focused. The keyboard
    // then goes to the step's way forward, or to the first control there is.
    function settle() {
        const w = Window.window
        const now = w ? w.activeFocusItem : null
        if (leaving || !keyboardDriven || (now !== flow && now !== current))
            return
        if (primaryButton.visible && primaryButton.enabled) {
            primaryButton.forceActiveFocus(Qt.TabFocusReason)
            return
        }
        // A question with nothing chosen beforehand gives no answer the keyboard to start with: Enter pressed once
        // too often on the step before must not answer it.
        if (current && current.question)
            return
        const stops = tabStops()
        if (stops.length > 0)
            stops[0].forceActiveFocus(Qt.TabFocusReason)
    }

    Connections {
        target: flow.Window.window

        function onActiveFocusItemChanged() {
            flow.focusMoved()
        }
    }

    // The shell's shortcuts are still registered under this layer. Claiming the
    // same keys here makes each press ambiguous, so neither side acts on it.
    Shortcut {
        sequences: ["Ctrl+P", "Ctrl+1", "Ctrl+2", "Ctrl+3", "Ctrl+4", "Ctrl+5", "Ctrl+6", "Ctrl+,", "Ctrl+B", "Alt+Left", "Back", "Alt+Right", "Forward", "Ctrl+N", "Ctrl+F"]
    }
    Shortcut {
        sequence: "Ctrl+K"
        enabled: flow.step !== "done" && flow.step !== "returning"
    }

    // Tab is taken here, before the window's own focus chain sees it, so it
    // can only move between this layer's controls (see tabStops).
    Shortcut {
        sequence: "Tab"
        enabled: flow.holding
        onActivated: flow.tab(true)
    }
    Shortcut {
        sequences: ["Shift+Tab", "Backtab"]
        enabled: flow.holding
        onActivated: flow.tab(false)
    }

    // Nothing reaches the shell while setup is up.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: wheel => wheel.accepted = true
        onPressed: flow.keyboardDriven = false

        Accessible.ignored: true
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

    // The steps between the two portals each stand in a place of their own.
    SetupBackdrop {
        anchors.fill: parent
        visible: opacity > 0
        opacity: flow.cinematic || flow.opening ? 0 : 1
        scene: flow.places[flow.step] || ""
        wide: flow.step !== "signin" && flow.step !== "import"

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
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
                    if (flow.keyboardDriven)
                        flow.showFocus()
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
                    // On the last screen there is nothing left to skip.
                    visible: !flow.returning && flow.step !== "done"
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
                            color: windowButton.modelData.act === "close" ? (windowButton.down ? Theme.closeDown : windowButton.hovered ? Theme.closeHover : "transparent") : windowButton.down ? Theme.pressed : windowButton.hovered ? Theme.hover : "transparent"
                        }
                        contentItem: Item {
                            Icon {
                                anchors.centerIn: parent
                                name: windowButton.modelData.icon
                                size: windowButton.modelData.act === "max" ? 11 : 15
                                color: windowButton.hovered ? (windowButton.modelData.act === "close" ? Theme.onArt : Theme.text) : Theme.textMuted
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
                // The arrow stands under the first letter of the title, its padding hanging over.
                x: -leftPadding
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
    // Any key does the same, see Keys.onPressed.
    MouseArea {
        anchors.fill: parent
        visible: flow.leaving
        acceptedButtons: Qt.AllButtons
        onPressed: flow.hurry()

        Accessible.ignored: true
    }

    Dialog {
        id: skipDialog
        title: qsTr("Skip the rest of setup?")
        subtitle: qsTr("Portal opens with your choices so far and the defaults for the rest. You can sign in, import instances and change everything else later in Settings.")
        actions: [
            Button {
                text: qsTr("Continue setup")
                onClicked: skipDialog.close()
            },
            Button {
                id: confirmSkip
                objectName: "confirmSkip"
                variant: "primary"
                text: qsTr("Skip setup")
                focus: true
                onClicked: {
                    skipDialog.close()
                    flow.leave(true)
                }
            }
        ]
        onOpened: confirmSkip.forceActiveFocus()
        onClosed: flow.reclaim()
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

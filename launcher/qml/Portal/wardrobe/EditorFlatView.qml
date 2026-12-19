import QtQuick
import Portal
import Portal.Skin

// The skin laid out flat, the way the PNG stores it. Zooms around the pointer,
// pans with the right or middle button, and reports the texel under the pointer.
Item {
    id: flat

    property SkinDocument document: null
    property bool showGrid: true
    property bool showParts: false
    property rect cursor            // texels the brush would cover, empty for none
    property rect mirrorCursor
    property string cursorShape: "brush"   // brush, pick

    signal texelPressed(int x, int y, int modifiers)
    signal texelDragged(int x, int y)
    signal texelReleased()
    signal texelHovered(int x, int y)   // -1, -1 when the pointer leaves the sheet

    // The strip along the bottom is kept clear for the readout and the zoom buttons.
    readonly property int footer: 32
    readonly property real viewHeight: height - footer
    readonly property real fit: Math.max(2, Math.floor((Math.min(width, viewHeight) - 24) / 64 * 4) / 4)
    readonly property real maximumZoom: 40
    property bool fitted: true
    property real zoom: fit
    property real panX: (width - 64 * zoom) / 2
    property real panY: (viewHeight - 64 * zoom) / 2
    readonly property var regions: {
        if (!document)
            return []
        document.slim   // the arm faces move with the arm style
        return document.regions()
    }
    // One entry per body part and layer: where its name goes.
    readonly property var partBlocks: {
        const groups = {}
        for (const r of regions) {
            const key = r.part + (r.overlay ? "+" : "")
            if (!groups[key])
                groups[key] = { name: r.name, overlay: r.overlay, left: 64, right: 0, top: 0 }
            const g = groups[key]
            g.left = Math.min(g.left, r.x)
            g.right = Math.max(g.right, r.x + r.width)
            if (r.front)
                g.top = r.y
        }
        return Object.values(groups)
    }

    // The keyboard's own place on the sheet, to paint without a pointer: the arrows move it a texel at a
    // time (with Shift eight), and Enter or Space held down is the left button held down there. At an
    // edge an arrow moves on to what is beside the sheet, and Down from the bottom row goes to the zoom
    // buttons; while the brush is down the arrows stay on the sheet.
    property int keyX: 12
    property int keyY: 12
    property bool keyDown: false

    activeFocusOnTab: true
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Skin sheet")
    Accessible.description: qsTr("Arrow keys move the brush, Enter paints, plus and minus zoom.")

    onActiveFocusChanged: {
        if (activeFocus) {
            texelHovered(keyX, keyY)
            reveal()
        } else {
            keyLift()
            if (!pointer.containsMouse)
                texelHovered(-1, -1)
        }
    }

    function keyLift() {
        if (!keyDown)
            return
        keyDown = false
        texelReleased()
    }

    function keyMove(dx, dy) {
        keyX = Math.max(0, Math.min(63, keyX + dx))
        keyY = Math.max(0, Math.min(63, keyY + dy))
        texelHovered(keyX, keyY)
        if (keyDown)
            texelDragged(keyX, keyY)
        reveal()
    }

    // Zoomed in, the sheet slides so the keyboard's texel stays two texels clear of the edges.
    function reveal() {
        if (fitted)
            return
        const margin = zoom * 2
        const left = panX + keyX * zoom
        const top = panY + keyY * zoom
        let x = panX
        let y = panY
        if (left < margin)
            x += margin - left
        else if (left + zoom > width - margin)
            x -= left + zoom - (width - margin)
        if (top < margin)
            y += margin - top
        else if (top + zoom > viewHeight - margin)
            y -= top + zoom - (viewHeight - margin)
        panX = held(x, width, 64 * zoom)
        panY = held(y, viewHeight, 64 * zoom)
    }

    function keyZoom(factor) {
        zoomAt(factor, panX + (keyX + 0.5) * zoom, panY + (keyY + 0.5) * zoom)
        texelHovered(keyX, keyY)
    }

    // Up from a zoom button comes back to the sheet. A controller's arrows go to the button alone.
    function backTo(event) {
        flat.forceActiveFocus(Qt.TabFocusReason)
        event.accepted = true
    }
    // A zoom button that its own press turns off would leave the keyboard on nothing: it goes to the sheet.
    function keepFocus(button, action) {
        const had = button.activeFocus
        action()
        if (had && !button.enabled)
            flat.forceActiveFocus(Qt.TabFocusReason)
    }

    // The controller's arrows come to the sheet first (see PadNav), and it gives back the ones it does not use.
    property bool padArrows: true

    Keys.onPressed: event => {
        // On the zoom buttons the keys are theirs.
        if (flat.Window.activeFocusItem !== flat)
            return
        const by = (event.modifiers & Qt.ShiftModifier) ? 8 : 1
        const press = event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space
        if (press) {
            if (!event.isAutoRepeat) {
                if (flat.keyDown) {
                    flat.keyLift()
                } else {
                    flat.keyDown = true
                    flat.texelPressed(flat.keyX, flat.keyY, event.modifiers)
                }
            }
        } else if (event.key === Qt.Key_Left) {
            if (flat.keyX === 0 && !flat.keyDown)
                return
            flat.keyMove(-by, 0)
        } else if (event.key === Qt.Key_Right) {
            if (flat.keyX === 63 && !flat.keyDown)
                return
            flat.keyMove(by, 0)
        } else if (event.key === Qt.Key_Up) {
            if (flat.keyY === 0 && !flat.keyDown)
                return
            flat.keyMove(0, -by)
        } else if (event.key === Qt.Key_Down) {
            if (flat.keyY === 63 && !flat.keyDown) {
                const to = zoomIn.enabled ? zoomIn : fitButton.enabled ? fitButton : null
                if (!to)
                    return
                to.forceActiveFocus(Qt.TabFocusReason)
            } else {
                flat.keyMove(0, by)
            }
        } else if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) {
            flat.keyZoom(1.6)
        } else if (event.key === Qt.Key_Minus) {
            flat.keyZoom(1 / 1.6)
        } else if (event.key === Qt.Key_0) {
            flat.refit()
        } else if (event.key === Qt.Key_Escape && flat.keyDown) {
            // Esc (B) in the middle of a stroke ends the stroke; the next one leaves the editor.
            flat.keyLift()
        } else {
            return
        }
        event.accepted = true
    }
    // A controller's A comes as a press and its release at once, so with a controller A puts the brush
    // down and A again lifts it, and the arrows draw in between (a line or a box too). The keyboard
    // paints while Enter is held.
    Keys.onReleased: event => {
        const press = event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space
        if (press && !event.isAutoRepeat && flat.keyDown && !Pad.active) {
            flat.keyLift()
            event.accepted = true
        }
    }

    function refit() {
        fitted = true
        zoom = Qt.binding(() => flat.fit)
        panX = Qt.binding(() => (flat.width - 64 * flat.zoom) / 2)
        panY = Qt.binding(() => (flat.viewHeight - 64 * flat.zoom) / 2)
    }

    // Keeps the sheet from being dragged out of reach.
    function held(pan, extent, size) {
        if (size <= extent - 28)
            return (extent - size) / 2
        return Math.max(extent - size - 14, Math.min(14, pan))
    }

    function zoomAt(factor, px, py) {
        const next = Math.max(fit, Math.min(maximumZoom, zoom * factor))
        if (next <= fit + 0.001) {
            refit()
            return
        }
        // The texel under the pointer stays under the pointer.
        const tx = (px - panX) / zoom
        const ty = (py - panY) / zoom
        fitted = false
        zoom = next
        panX = held(px - tx * next, width, 64 * next)
        panY = held(py - ty * next, viewHeight, 64 * next)
    }

    // The texel column and row under a point, or -1 off the sheet. Plain numbers: this runs on every pointer move.
    function texelX(px, py) {
        const x = Math.floor((px - sheet.x) / sheet.scaleNow)
        const y = Math.floor((py - sheet.y) / sheet.scaleNow)
        return x >= 0 && y >= 0 && x < 64 && y < 64 ? x : -1
    }
    function texelY(px, py) {
        const x = Math.floor((px - sheet.x) / sheet.scaleNow)
        const y = Math.floor((py - sheet.y) / sheet.scaleNow)
        return x >= 0 && y >= 0 && x < 64 && y < 64 ? y : -1
    }

    Behavior on zoom {
        enabled: !flat.fitted && !pointer.panning
        NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
    }
    Behavior on panX {
        enabled: !flat.fitted && !pointer.panning
        NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
    }
    Behavior on panY {
        enabled: !flat.fitted && !pointer.panning
        NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line

        FocusRing {
            visible: flat.activeFocus
            ringRadius: Theme.radiusLg
        }
    }

    Item {
        anchors.fill: parent
        anchors.margins: 1
        anchors.bottomMargin: flat.footer
        clip: true

        Item {
            id: sheet

            readonly property real scaleNow: flat.zoom

            x: Math.round(flat.panX)
            y: Math.round(flat.panY)
            width: Math.round(64 * flat.zoom)
            height: Math.round(64 * flat.zoom)

            Rectangle {
                anchors.fill: parent
                color: Theme.window
            }
            Image {
                anchors.fill: parent
                source: "checker.png"
                fillMode: Image.Tile
                smooth: false
                opacity: Theme.dark ? 0.16 : 0.22
            }
            SkinCanvas {
                anchors.fill: parent
                document: flat.document
                grid: flat.showGrid && flat.zoom >= 7
                gridColor: Theme.dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.12)
            }

            // Body part outlines. At most 72 faces, so a Repeater is fine here.
            Repeater {
                model: flat.showParts ? flat.regions : []

                Rectangle {
                    required property var modelData

                    x: Math.round(modelData.x * flat.zoom)
                    y: Math.round(modelData.y * flat.zoom)
                    width: Math.round((modelData.x + modelData.width) * flat.zoom) - x + 1
                    height: Math.round((modelData.y + modelData.height) * flat.zoom) - y + 1
                    color: "transparent"
                    border.width: 1
                    border.color: modelData.overlay ? Theme.alpha(Theme.info, 0.7) : Theme.alpha(Theme.accent, 0.8)
                }
            }

            Repeater {
                model: flat.showParts ? flat.partBlocks : []

                Label {
                    required property var modelData

                    readonly property real span: (modelData.right - modelData.left) * flat.zoom

                    visible: span > implicitWidth + 4
                    x: Math.round(modelData.left * flat.zoom + (span - implicitWidth) / 2)
                    y: Math.round(modelData.top * flat.zoom) + 4
                    text: modelData.name
                    role: "meta"
                    color: "#ffffff"
                    style: Text.Outline
                    styleColor: Qt.rgba(0, 0, 0, 0.8)
                }
            }

            // The brush outline and, fainter, its twin on the other side when mirroring.
            Rectangle {
                visible: flat.mirrorCursor.width > 0
                x: Math.round(flat.mirrorCursor.x * flat.zoom) - 1
                y: Math.round(flat.mirrorCursor.y * flat.zoom) - 1
                width: Math.round((flat.mirrorCursor.x + flat.mirrorCursor.width) * flat.zoom) - x + 1
                height: Math.round((flat.mirrorCursor.y + flat.mirrorCursor.height) * flat.zoom) - y + 1
                color: "transparent"
                border.width: 1
                border.color: "#000000"
                opacity: 0.55

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    color: "transparent"
                    border.width: 1
                    border.color: "#ffffff"
                }
            }
            Rectangle {
                visible: flat.cursor.width > 0
                x: Math.round(flat.cursor.x * flat.zoom) - 1
                y: Math.round(flat.cursor.y * flat.zoom) - 1
                width: Math.round((flat.cursor.x + flat.cursor.width) * flat.zoom) - x + 1
                height: Math.round((flat.cursor.y + flat.cursor.height) * flat.zoom) - y + 1
                color: "transparent"
                border.width: 1
                border.color: "#000000"

                // In the accent while the keyboard holds the brush down.
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    color: "transparent"
                    border.width: 1
                    border.color: flat.keyDown ? Theme.accent : "#ffffff"
                }
            }
        }

        MouseArea {
            id: pointer

            property bool panning: false
            property point grab

            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            preventStealing: true
            cursorShape: panning ? Qt.ClosedHandCursor : flat.cursorShape === "pick" ? Qt.PointingHandCursor : Qt.CrossCursor

            onPressed: mouse => {
                if (mouse.button !== Qt.LeftButton) {
                    panning = true
                    grab = Qt.point(mouse.x - flat.panX, mouse.y - flat.panY)
                    flat.fitted = false
                    return
                }
                const tx = flat.texelX(mouse.x, mouse.y)
                if (tx >= 0)
                    flat.texelPressed(tx, flat.texelY(mouse.x, mouse.y), mouse.modifiers)
            }
            onPositionChanged: mouse => {
                if (panning) {
                    flat.panX = flat.held(mouse.x - grab.x, flat.width, 64 * flat.zoom)
                    flat.panY = flat.held(mouse.y - grab.y, flat.viewHeight, 64 * flat.zoom)
                    return
                }
                const tx = flat.texelX(mouse.x, mouse.y)
                const ty = flat.texelY(mouse.x, mouse.y)
                flat.texelHovered(tx, ty)
                if (pressed && tx >= 0)
                    flat.texelDragged(tx, ty)
            }
            onReleased: mouse => {
                if (panning) {
                    panning = false
                    return
                }
                flat.texelReleased()
            }
            onCanceled: {
                panning = false
                flat.texelReleased()
            }
            onExited: flat.texelHovered(-1, -1)
            onDoubleClicked: mouse => {
                if (mouse.button !== Qt.LeftButton)
                    flat.refit()
            }
            onWheel: wheel => {
                flat.zoomAt(Math.pow(1.25, wheel.angleDelta.y / 120), wheel.x, wheel.y)
                flat.texelHovered(flat.texelX(wheel.x, wheel.y), flat.texelY(wheel.x, wheel.y))
            }
        }
    }

    Row {
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 3
        spacing: 2

        IconButton {
            id: zoomOut
            objectName: "flatZoomOut"
            extent: 28
            iconName: "zoom-out"
            iconSize: 15
            enabled: !flat.fitted
            tip: qsTr("Zoom out")
            property bool padArrows: true
            Keys.onUpPressed: event => flat.backTo(event)
            onClicked: flat.keepFocus(zoomOut, () => flat.zoomAt(1 / 1.6, flat.width / 2, flat.height / 2))
        }
        IconButton {
            id: zoomIn
            objectName: "flatZoomIn"
            extent: 28
            iconName: "zoom-in"
            iconSize: 15
            enabled: flat.zoom < flat.maximumZoom - 0.01
            tip: qsTr("Zoom in")
            property bool padArrows: true
            Keys.onUpPressed: event => flat.backTo(event)
            onClicked: flat.keepFocus(zoomIn, () => flat.zoomAt(1.6, flat.width / 2, flat.height / 2))
        }
        IconButton {
            id: fitButton
            objectName: "flatFit"
            extent: 28
            iconName: "maximize"
            iconSize: 15
            enabled: !flat.fitted
            tip: qsTr("Fit the whole sheet")
            property bool padArrows: true
            Keys.onUpPressed: event => flat.backTo(event)
            onClicked: flat.keepFocus(fitButton, () => flat.refit())
        }
    }
}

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

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    color: "transparent"
                    border.width: 1
                    border.color: "#ffffff"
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
            objectName: "flatZoomOut"
            extent: 28
            iconName: "zoom-out"
            iconSize: 15
            enabled: !flat.fitted
            tip: qsTr("Zoom out")
            onClicked: flat.zoomAt(1 / 1.6, flat.width / 2, flat.height / 2)
        }
        IconButton {
            objectName: "flatZoomIn"
            extent: 28
            iconName: "zoom-in"
            iconSize: 15
            enabled: flat.zoom < flat.maximumZoom - 0.01
            tip: qsTr("Zoom in")
            onClicked: flat.zoomAt(1.6, flat.width / 2, flat.height / 2)
        }
        IconButton {
            objectName: "flatFit"
            extent: 28
            iconName: "maximize"
            iconSize: 15
            enabled: !flat.fitted
            tip: qsTr("Fit the whole sheet")
            onClicked: flat.refit()
        }
    }
}

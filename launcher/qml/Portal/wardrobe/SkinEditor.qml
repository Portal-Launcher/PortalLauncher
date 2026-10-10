import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "../Format.js" as Format

// Paints on a skin. The model and the flat sheet show the same document, so a
// stroke on one appears on the other as it is drawn.
Item {
    id: editor

    property var skin: null             // the saved skin being edited
    property string tool: "pencil"      // pencil, eraser, fill, pick, line, box, shade, lighten, noise
    property int brush: 1
    property string surface: "base"     // where a click on the model lands: base, overlay
    property bool showGrid: true
    property bool showParts: false
    property bool blocked: false        // a dialog is open, keys belong to it
    property var recent: []
    property var swatches: []           // colors already in the skin

    property point hover: Qt.point(-1, -1)
    property bool stroking: false
    property point last: Qt.point(-1, -1)
    property string lastFace: ""
    property point anchor: Qt.point(-1, -1)   // where a line or a box started
    property var hiddenParts: []              // body parts taken off the model to reach what is behind them

    signal closeRequested()
    signal saveRequested()
    signal saveAsRequested()
    signal replaceRequested()
    signal exportRequested()

    readonly property alias document: doc
    readonly property alias modelView: model
    readonly property alias flatView: flat
    readonly property alias colors: picker
    readonly property bool modified: doc.modified
    readonly property int gutter: 28
    readonly property bool tight: width < 940
    readonly property bool brushTool: tool === "pencil" || tool === "eraser" || tool === "line" || touchTool
    readonly property bool touchTool: tool === "shade" || tool === "lighten" || tool === "noise"
    readonly property bool shapeTool: tool === "line" || tool === "box"
    readonly property var partNames: [
        { key: "head", label: qsTr("Head") }, { key: "body", label: qsTr("Body") },
        { key: "rightArm", label: qsTr("Right arm") }, { key: "leftArm", label: qsTr("Left arm") },
        { key: "rightLeg", label: qsTr("Right leg") }, { key: "leftLeg", label: qsTr("Left leg") }
    ]

    function togglePart(key) {
        hiddenParts = hiddenParts.indexOf(key) >= 0 ? hiddenParts.filter(k => k !== key) : hiddenParts.concat([key])
    }
    readonly property var none: Qt.rect(0, 0, 0, 0)

    // What the brush would touch at the hovered texel, and its twin when mirroring.
    readonly property rect cursorRect: hover.x < 0 ? none : doc.brushRect(hover.x, hover.y, brushTool ? brush : 1)
    readonly property rect mirrorRect: {
        if (hover.x < 0 || !doc.mirror || tool === "pick")
            return none
        const a = doc.mirrorOf(cursorRect.x, cursorRect.y)
        const b = doc.mirrorOf(cursorRect.x + cursorRect.width - 1, cursorRect.y + cursorRect.height - 1)
        const twin = Qt.rect(Math.min(a.x, b.x), Math.min(a.y, b.y), Math.abs(a.x - b.x) + 1, Math.abs(a.y - b.y) + 1)
        return twin.x === cursorRect.x && twin.y === cursorRect.y ? none : twin
    }
    readonly property var hoverRegion: hover.x < 0 ? ({}) : doc.regionAt(hover.x, hover.y)
    readonly property rect regionRect: hoverRegion.width > 0 ? Qt.rect(hoverRegion.x, hoverRegion.y, hoverRegion.width, hoverRegion.height) : none

    function load(record) {
        skin = record
        doc.slim = record.slim
        const ok = doc.load(record.file)
        tool = "pencil"
        hover = Qt.point(-1, -1)
        stroking = false
        hiddenParts = []
        swatches = doc.palette(16)
        flat.refit()
        model.resetView()
        return ok
    }

    function ink() {
        return tool === "eraser" ? Qt.rgba(0, 0, 0, 0) : picker.value
    }

    function remember(c) {
        const key = picker.hex(c)
        recent = [c].concat(recent.filter(other => picker.hex(other) !== key)).slice(0, 8)
    }

    function takeColor(x, y) {
        const c = doc.pixel(x, y)
        if (c.a === 0)
            return
        picker.setColor(c)
        if (tool === "pick")
            tool = "pencil"
    }

    // The two views report presses in texels. `face` says which surface the
    // texel is on; a stroke only draws a joined line while it stays on one.
    function press(x, y, face, pickOnly) {
        if (tool === "pick" || pickOnly) {
            takeColor(x, y)
            return
        }
        if (tool !== "eraser")
            remember(picker.value)
        if (tool === "fill") {
            doc.fill(x, y, ink())
            swatches = doc.palette(16)
            return
        }
        doc.beginStroke()
        stroking = true
        if (touchTool)
            doc.adjust(x, y, tool, brush)
        else
            doc.paint(x, y, ink(), tool === "box" ? 1 : brush)
        last = Qt.point(x, y)
        anchor = Qt.point(x, y)
        lastFace = face
    }

    function drag(x, y, face) {
        if (!stroking || (x === last.x && y === last.y))
            return
        if (shapeTool) {
            // Drawn again from where the stroke began on every move, so it follows the pointer like a rubber band.
            if (face !== lastFace)
                return
            doc.rewindStroke()
            if (tool === "line")
                doc.line(anchor.x, anchor.y, x, y, ink(), brush)
            else
                doc.rectangle(anchor.x, anchor.y, x, y, ink())
            last = Qt.point(x, y)
            return
        }
        if (touchTool) {
            if (face === lastFace)
                doc.adjustLine(last.x, last.y, x, y, tool, brush)
            else
                doc.adjust(x, y, tool, brush)
        } else if (face === lastFace) {
            doc.line(last.x, last.y, x, y, ink(), brush)
        } else {
            doc.paint(x, y, ink(), brush)
        }
        last = Qt.point(x, y)
        lastFace = face
    }

    function release() {
        if (!stroking)
            return
        stroking = false
        doc.endStroke()
        swatches = doc.palette(16)
    }

    function undo() {
        doc.undo()
        swatches = doc.palette(16)
    }

    function redo() {
        doc.redo()
        swatches = doc.palette(16)
    }

    function replaceTexture(file) {
        const ok = doc.replace(file)
        if (ok)
            swatches = doc.palette(16)
        return ok
    }

    SkinDocument {
        id: doc
    }

    Keys.onEscapePressed: editor.closeRequested()

    Shortcut { enabled: editor.visible && !editor.blocked; sequences: [StandardKey.Undo]; onActivated: editor.undo() }
    Shortcut { enabled: editor.visible && !editor.blocked; sequences: ["Ctrl+Y", "Ctrl+Shift+Z"]; onActivated: editor.redo() }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "Ctrl+S"; onActivated: editor.saveRequested() }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "B"; onActivated: editor.tool = "pencil" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "E"; onActivated: editor.tool = "eraser" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "G"; onActivated: editor.tool = "fill" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "I"; onActivated: editor.tool = "pick" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "L"; onActivated: editor.tool = "line" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "R"; onActivated: editor.tool = "box" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "D"; onActivated: editor.tool = "shade" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "H"; onActivated: editor.tool = "lighten" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "N"; onActivated: editor.tool = "noise" }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "M"; onActivated: doc.mirror = !doc.mirror }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "["; onActivated: editor.brush = Math.max(1, editor.brush - 1) }
    Shortcut { enabled: editor.visible && !editor.blocked; sequence: "]"; onActivated: editor.brush = Math.min(3, editor.brush + 1) }

    // Header: where you are, and the ways out
    Item {
        id: header
        x: editor.gutter
        y: 18
        width: parent.width - editor.gutter * 2
        height: 38

        IconButton {
            id: back
            objectName: "editorBack"
            x: -8
            anchors.verticalCenter: parent.verticalCenter
            iconName: "arrow-left"
            tip: qsTr("Back to the wardrobe")
            shortcut: "Esc"
            onClicked: editor.closeRequested()
        }
        Column {
            anchors.left: back.right
            anchors.leftMargin: 8
            anchors.right: headerActions.left
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3

            Label {
                width: parent.width
                text: editor.skin ? editor.skin.name : ""
                role: "heading"
            }
            Row {
                spacing: 6

                Rectangle {
                    width: 6
                    height: 6
                    radius: 3
                    anchors.verticalCenter: parent.verticalCenter
                    color: doc.modified ? Theme.warning : Theme.textDim
                }
                Label {
                    text: doc.modified ? qsTr("Editing, not saved yet") : qsTr("Editing, everything saved")
                    role: "meta"
                    color: Theme.textDim
                }
            }
        }

        Row {
            id: headerActions
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            IconButton {
                id: moreButton
                objectName: "editorMore"
                iconName: "ellipsis"
                tip: qsTr("More")
                onClicked: moreMenu.popup(moreButton, moreButton.width - 230, moreButton.height + 6)

                Menu {
                    id: moreMenu

                    MenuItem {
                        text: doc.slim ? qsTr("Convert to classic arms") : qsTr("Convert to slim arms")
                        iconName: "replace"
                        onTriggered: {
                            doc.convertArms(!doc.slim)
                            editor.swatches = doc.palette(16)
                        }
                    }
                    MenuItem {
                        text: qsTr("Clear the overlay layer")
                        iconName: "eraser"
                        onTriggered: doc.clearLayer(true)
                    }
                    MenuItem {
                        objectName: "editorExport"
                        text: qsTr("Export a copy as PNG")
                        iconName: "download"
                        onTriggered: editor.exportRequested()
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("Undo every change")
                        iconName: "undo-2"
                        enabled: doc.modified
                        onTriggered: {
                            if (editor.skin)
                                doc.replace(editor.skin.file)
                        }
                    }
                }
            }
            Button {
                objectName: "editorReplace"
                iconName: "image-up"
                text: editor.tight ? "" : qsTr("Replace texture")
                tip: editor.tight ? qsTr("Replace texture from a file") : qsTr("Swap in a PNG from disk. You can undo it.")
                onClicked: editor.replaceRequested()
            }
            Button {
                objectName: "editorSaveAs"
                text: qsTr("Save as new")
                tip: qsTr("Keep the original and add this as another skin")
                onClicked: editor.saveAsRequested()
            }
            Button {
                objectName: "editorSave"
                variant: "primary"
                iconName: "save"
                text: qsTr("Save")
                enabled: doc.modified
                tip: "Ctrl+S"
                onClicked: editor.saveRequested()
            }
        }
    }

    // Tools
    Item {
        id: toolbar
        x: editor.gutter
        y: 68
        width: parent.width - editor.gutter * 2
        height: Theme.controlHeight

        Row {
            height: parent.height
            spacing: 12

            Segmented {
                objectName: "editorTools"
                value: editor.tool
                options: [
                    { value: "pencil", icon: "pencil", tip: qsTr("Pencil (B)") },
                    { value: "eraser", icon: "eraser", tip: qsTr("Eraser (E)") },
                    { value: "fill", icon: "paint-bucket", tip: qsTr("Fill one face (G)") },
                    { value: "pick", icon: "pipette", tip: qsTr("Pick a color from the skin (I, or hold Alt)") },
                    { value: "line", icon: "minus", tip: qsTr("Straight line (L)") },
                    { value: "box", icon: "square", tip: qsTr("Box outline (R)") },
                    { value: "shade", icon: "moon", tip: qsTr("Darken what is there (D)") },
                    { value: "lighten", icon: "sun", tip: qsTr("Lighten what is there (H)") },
                    { value: "noise", icon: "dices", tip: qsTr("Grain: nudge each pixel a little lighter or darker (N)") }
                ]
                onPicked: v => {
                    editor.tool = v
                    value = Qt.binding(() => editor.tool)
                }
            }

            Row {
                height: parent.height
                spacing: 7
                opacity: editor.brushTool ? 1 : 0.45

                Label {
                    visible: !editor.tight
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Size")
                    role: "small"
                    color: Theme.textMuted
                }
                Segmented {
                    objectName: "editorBrush"
                    value: editor.brush
                    options: [
                        { value: 1, label: "1", tip: qsTr("1 pixel") },
                        { value: 2, label: "2", tip: qsTr("2 by 2 pixels") },
                        { value: 3, label: "3", tip: qsTr("3 by 3 pixels") }
                    ]
                    onPicked: v => {
                        editor.brush = v
                        value = Qt.binding(() => editor.brush)
                    }
                }
            }

            Row {
                height: parent.height
                spacing: 7

                Label {
                    visible: !editor.tight
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Paint on")
                    role: "small"
                    color: Theme.textMuted
                }
                Segmented {
                    objectName: "editorLayer"
                    value: editor.surface
                    options: [
                        { value: "base", label: qsTr("Base"), tip: qsTr("The body itself. The overlay is hidden on the model while you paint it.") },
                        { value: "overlay", label: qsTr("Overlay"), tip: qsTr("The outer layer: hat, jacket, sleeves, trousers") }
                    ]
                    onPicked: v => {
                        editor.surface = v
                        value = Qt.binding(() => editor.surface)
                    }
                }
            }

            Row {
                height: parent.height
                spacing: 2

                IconButton {
                    objectName: "editorMirror"
                    iconName: "flip-horizontal-2"
                    active: doc.mirror
                    tip: qsTr("Mirror left and right")
                    shortcut: "M"
                    onClicked: doc.mirror = !doc.mirror
                }
                IconButton {
                    objectName: "editorGrid"
                    iconName: "grid-3x3"
                    active: editor.showGrid
                    tip: qsTr("Pixel grid when zoomed in")
                    onClicked: editor.showGrid = !editor.showGrid
                }
                IconButton {
                    objectName: "editorParts"
                    iconName: "scan"
                    active: editor.showParts
                    tip: qsTr("Outline the body parts: violet for the base, blue for the overlay")
                    onClicked: editor.showParts = !editor.showParts
                }
                IconButton {
                    id: hideButton
                    objectName: "editorHideParts"
                    iconName: "eye-off"
                    active: editor.hiddenParts.length > 0
                    tip: hideMenu.opened ? "" : qsTr("Take body parts off the model to reach what is behind them")
                    onClicked: hideMenu.popup(hideButton, 0, hideButton.height + 6)

                    Menu {
                        id: hideMenu

                        Repeater {
                            model: editor.partNames

                            MenuItem {
                                required property var modelData
                                objectName: "hide-" + modelData.key
                                text: editor.hiddenParts.indexOf(modelData.key) >= 0 ? qsTr("Show %1").arg(modelData.label.toLowerCase()) : qsTr("Hide %1").arg(modelData.label.toLowerCase())
                                iconName: editor.hiddenParts.indexOf(modelData.key) >= 0 ? "eye-off" : "eye"
                                onTriggered: editor.togglePart(modelData.key)
                            }
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTr("Show everything")
                            iconName: "eye"
                            enabled: editor.hiddenParts.length > 0
                            onTriggered: editor.hiddenParts = []
                        }
                    }
                }
            }
        }

        Row {
            anchors.right: parent.right
            height: parent.height
            spacing: 2

            IconButton {
                objectName: "editorUndo"
                iconName: "undo-2"
                enabled: doc.canUndo
                tip: qsTr("Undo")
                shortcut: "Ctrl+Z"
                onClicked: editor.undo()
            }
            IconButton {
                objectName: "editorRedo"
                iconName: "redo-2"
                enabled: doc.canRedo
                tip: qsTr("Redo")
                shortcut: "Ctrl+Y"
                onClicked: editor.redo()
            }
        }
    }

    // Work area: model, sheet, colors
    Item {
        id: body
        x: editor.gutter
        y: 116
        width: parent.width - editor.gutter * 2
        height: parent.height - y - 24

        readonly property int sideWidth: editor.tight ? 196 : 224
        readonly property real shared: width - sideWidth - 24
        readonly property real flatWidth: Math.round(Math.max(shared * 0.5, Math.min(shared * 0.62, height)))

        Item {
            id: modelPanel
            width: body.shared - body.flatWidth
            height: parent.height

            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusLg
                color: Theme.sunken
                border.width: 1
                border.color: Theme.line
            }

            SkinView {
                id: model
                objectName: "editorModel"
                anchors.fill: parent
                anchors.margins: 4
                anchors.bottomMargin: 32
                document: doc
                slim: doc.slim
                pose: "spread"
                paused: true
                interactive: true
                dragButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                yaw: 28
                pitch: 9
                homeYaw: 28
                homePitch: 9
                maximumZoom: 5
                showHat: editor.surface === "overlay"
                showJacket: editor.surface === "overlay"
                showSleeves: editor.surface === "overlay"
                showPants: editor.surface === "overlay"
                showCape: false
                hiddenParts: editor.hiddenParts
                grid: editor.showGrid
                cursorRect: editor.cursorRect
                mirrorCursorRect: editor.mirrorRect
                highlightRect: editor.showParts ? editor.regionRect : editor.none
                shadowColor: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.24)
                rimColor: Theme.dark ? Theme.mix(Theme.text, Theme.accent, 0.35) : Theme.surface
                placeholderColor: Theme.hover
                fadeDuration: 0

                MouseArea {
                    id: brushArea

                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: editor.hover.x < 0 ? Qt.OpenHandCursor : editor.tool === "pick" ? Qt.PointingHandCursor : Qt.CrossCursor

                    function probe(mouse, visibleOnly) {
                        const target = visibleOnly ? SkinView.PickVisible : editor.surface === "overlay" ? SkinView.PickOverlay : SkinView.PickBase
                        return model.pick(mouse.x, mouse.y, target)
                    }

                    function faceOf(hit) {
                        return hit.part + "/" + hit.face + (hit.overlay ? "/o" : "/b")
                    }

                    onPressed: mouse => {
                        editor.forceActiveFocus()
                        const picking = editor.tool === "pick" || (mouse.modifiers & Qt.AltModifier) !== 0
                        const hit = probe(mouse, picking)
                        if (!hit.hit) {
                            // Empty space belongs to the view: the press falls through and turns the model.
                            mouse.accepted = false
                            return
                        }
                        editor.press(hit.x, hit.y, faceOf(hit), picking)
                    }
                    onPositionChanged: mouse => {
                        const hit = probe(mouse, editor.tool === "pick")
                        editor.hover = hit.hit ? Qt.point(hit.x, hit.y) : Qt.point(-1, -1)
                        if (pressed && hit.hit)
                            editor.drag(hit.x, hit.y, faceOf(hit))
                    }
                    onReleased: editor.release()
                    onCanceled: editor.release()
                    onExited: editor.hover = Qt.point(-1, -1)
                }
            }

            Label {
                x: 12
                y: 10
                visible: editor.surface === "base" || editor.hiddenParts.length > 0
                text: editor.hiddenParts.length > 0 ? Format.count(editor.hiddenParts.length, qsTr("1 part hidden"), qsTr("%1 parts hidden")) : qsTr("Overlay hidden")
                role: "meta"
                color: Theme.textDim
            }
            Label {
                x: 12
                width: parent.width - 24 - 34
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                text: qsTr("Drag off the model to turn it")
                role: "small"
                color: Theme.textDim
            }
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
                extent: 28
                iconName: "rotate-ccw"
                iconSize: 15
                tip: qsTr("Reset the view")
                onClicked: model.resetView()
            }
        }

        Item {
            id: flatPanel
            anchors.left: modelPanel.right
            anchors.leftMargin: 12
            width: body.flatWidth
            height: parent.height

            EditorFlatView {
                id: flat
                objectName: "editorFlat"
                anchors.fill: parent
                document: doc
                showGrid: editor.showGrid
                showParts: editor.showParts
                cursor: editor.cursorRect
                mirrorCursor: editor.mirrorRect
                cursorShape: editor.tool === "pick" ? "pick" : "brush"
                onTexelPressed: (x, y, modifiers) => {
                    editor.forceActiveFocus()
                    editor.press(x, y, "sheet", (modifiers & Qt.AltModifier) !== 0)
                }
                onTexelDragged: (x, y) => editor.drag(x, y, "sheet")
                onTexelReleased: editor.release()
                onTexelHovered: (x, y) => editor.hover = Qt.point(x, y)
            }

            // What is under the pointer, in words
            Label {
                x: 12
                width: parent.width - 24 - 92
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                text: {
                    if (editor.hover.x < 0)
                        return qsTr("Right-drag to move the sheet")
                    const r = editor.hoverRegion
                    const where = r.name ? r.name + "  /  " + r.face + "  /  " + (r.overlay ? qsTr("overlay") : qsTr("base")) : qsTr("unused")
                    return where + "  /  " + editor.hover.x + ", " + editor.hover.y
                }
                role: "meta"
                tabular: true
                color: Theme.textDim
            }
        }

        Panel {
            id: side
            anchors.right: parent.right
            width: body.sideWidth
            height: parent.height
            clip: true

            Column {
                id: sideColumn
                x: 14
                y: 14
                width: parent.width - 28
                spacing: 0

                SkinColorPicker {
                    id: picker
                    width: parent.width
                    onEdited: {
                        if (editor.tool === "eraser" || editor.tool === "pick")
                            editor.tool = "pencil"
                    }
                }

                Item { width: 1; height: 16 }

                Label {
                    text: qsTr("Recent")
                    role: "meta"
                    color: Theme.textDim
                }
                Item { width: 1; height: 8 }
                Item {
                    width: parent.width
                    height: 22

                    Row {
                        spacing: 4

                        Repeater {
                            model: editor.recent

                            ColorSwatch {
                                required property color modelData
                                tone: modelData
                                onClicked: {
                                    picker.setColor(modelData)
                                    picker.edited()
                                }
                            }
                        }
                    }
                    Label {
                        visible: editor.recent.length === 0
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Colors you paint with land here")
                        role: "small"
                        color: Theme.textDim
                    }
                }

                Item { width: 1; height: 16 }

                Label {
                    text: qsTr("In this skin")
                    role: "meta"
                    color: Theme.textDim
                }
                Item { width: 1; height: 8 }
                Flow {
                    objectName: "skinPalette"
                    width: parent.width
                    spacing: 4

                    Repeater {
                        model: editor.swatches

                        ColorSwatch {
                            required property color modelData
                            tone: modelData
                            selected: picker.hex(modelData) === picker.hex(picker.value)
                            onClicked: {
                                picker.setColor(modelData)
                                picker.edited()
                            }
                        }
                    }
                }
            }

            // The keys worth knowing, when the panel has room to spare
            Column {
                id: keyHints
                x: 14
                width: parent.width - 28
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 14
                spacing: 8
                visible: side.height - sideColumn.y - sideColumn.height > height + 34

                Label {
                    text: qsTr("Keys")
                    role: "meta"
                    color: Theme.textDim
                }
                Grid {
                    width: parent.width
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 6

                    Repeater {
                        model: [
                            { keys: "B", does: qsTr("Pencil") },
                            { keys: "E", does: qsTr("Eraser") },
                            { keys: "G", does: qsTr("Fill") },
                            { keys: "I", does: qsTr("Pick") },
                            { keys: "L", does: qsTr("Line") },
                            { keys: "R", does: qsTr("Box") },
                            { keys: "D", does: qsTr("Darken") },
                            { keys: "H", does: qsTr("Lighten") },
                            { keys: "M", does: qsTr("Mirror") },
                            { keys: "[ ]", does: qsTr("Size") },
                            { keys: "Alt", does: qsTr("Pick once") },
                            { keys: "Esc", does: qsTr("Leave") }
                        ]

                        Row {
                            required property var modelData
                            width: (keyHints.width - 8) / 2
                            spacing: 7

                            Rectangle {
                                width: Math.max(20, keyLabel.implicitWidth + 10)
                                height: 20
                                radius: 5
                                color: Theme.raised
                                border.width: 1
                                border.color: Theme.line

                                Label {
                                    id: keyLabel
                                    anchors.centerIn: parent
                                    text: parent.parent.modelData.keys
                                    role: "meta"
                                    color: Theme.textMuted
                                }
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                text: parent.modelData.does
                                role: "small"
                                color: Theme.textMuted
                            }
                        }
                    }
                }
            }
        }
    }
}

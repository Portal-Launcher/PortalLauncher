import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords
import "../stats/StatsWords.js" as StatsWords

// A screenshot at full size over the whole window. Left and Right step through the pictures it was
// opened from, the wheel and a double click go closer, Esc closes.
T.Popup {
    id: box

    property var shots: null             // InstanceScreenshots
    // The pictures to step through, by id; null for all of them.
    property var only: null
    property string shotId: ""
    // Told which picture was on when it closes, so the gallery can be there too.
    property var whenDone: null
    // Where the picture was, for when it is deleted.
    property int place: 0

    // From the call that opens it until it is closed. Nothing is made for a viewer nobody looks at.
    property bool live: false
    readonly property var all: {
        if (!live)
            return []
        const every = shots ? shots.all : []
        if (only === null)
            return every
        const wanted = new Set(only)
        return every.filter(s => wanted.has(s.shotId))
    }
    readonly property int index: all.findIndex(s => s.shotId === shotId)
    readonly property var shot: index >= 0 ? all[index] : null
    // Who was in the game when it was taken.
    readonly property var company: shot && shots.instance && Evenings.revision >= 0 ? Evenings.withAt(shots.instance.instanceId, shot.taken) : []
    readonly property bool starred: shot !== null && shots.favorites[shotId] === true
    // Read from the file when the picture is looked at.
    readonly property size fullSize: shot && opened ? shots.sizeOf(shot) : Qt.size(0, 0)

    // The window's own message about a deleted picture would cover the buttons up here. The way back is offered below them.
    // Several in a row come back together.
    property var undoTokens: []
    property int undoCount: 0
    property string undoName: ""
    signal undoLeft(string name, int count, var tokens)
    property string undoId: ""
    Connections {
        target: box.shots
        enabled: box.visible
        function onRemoved(name, count, token) {
            if (token === 0)
                return
            box.undoTokens = box.undoTokens.concat([token])
            box.undoCount += count
            box.undoName = name
            undoTime.restart()
        }
    }
    Timer {
        id: undoTime
        interval: 8000
        onTriggered: box.forgetUndo()
    }
    function forgetUndo() {
        undoTokens = []
        undoCount = 0
    }
    function removeShot() {
        if (!shot)
            return
        undoId = shotId
        shots.remove([shotId])
    }
    function undoRemove() {
        const tokens = undoTokens.slice().reverse()
        const id = undoId
        forgetUndo()
        if (tokens.filter(token => shots.undoRemove(token)).length === 0)
            return
        // It is on the list again once the folder has been read.
        wanted = id
    }
    property string wanted: ""

    // 1 is the whole picture in sight.
    property real zoom: 1
    readonly property bool closeUp: zoom > 1.001
    property bool gliding: false

    function show(i) {
        only = null
        whenDone = null
        live = true
        go(Math.max(0, Math.min(all.length - 1, i)))
        open()
    }

    function showFrom(ids, id, done) {
        only = ids
        whenDone = done ?? null
        live = true
        shotId = id
        place = Math.max(0, index)
        fit()
        open()
    }

    function go(i) {
        if (i < 0 || i >= all.length)
            return
        fit()
        place = i
        shotId = all[i].shotId
    }

    function step(delta) {
        if (all.length > 0)
            go(((index < 0 ? place : index) + delta + all.length) % all.length)
    }

    function fit() {
        gliding = false
        zoom = 1
        pan.x = 0
        pan.y = 0
    }

    // As close as one dot of the picture on one of the screen, or three times when it is a small one.
    readonly property real closest: Math.max(3, full.paintedWidth > 0 && fullSize.width > 0 ? fullSize.width / (full.paintedWidth * stage.Screen.devicePixelRatio) * 2 : 3)

    // Goes closer around a point of the frame, which stays where it is.
    function zoomTo(next, x, y, glide) {
        next = Math.max(1, Math.min(closest, next))
        const k = next / zoom
        const cx = x - frame.width / 2
        const cy = y - frame.height / 2
        gliding = glide === true
        const px = next <= 1 ? 0 : cx - (cx - pan.x) * k
        const py = next <= 1 ? 0 : cy - (cy - pan.y) * k
        zoom = next
        moveTo(px, py)
    }

    // The picture's edge does not come further in than the frame's.
    function moveTo(x, y) {
        const free = (size, room) => Math.max(0, (size * zoom - room) / 2)
        const fx = free(full.paintedWidth, frame.width)
        const fy = free(full.paintedHeight, frame.height)
        pan.x = Math.max(-fx, Math.min(fx, x))
        pan.y = Math.max(-fy, Math.min(fy, y))
    }

    parent: T.Overlay.overlay
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    padding: 0
    modal: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape

    onAllChanged: {
        if (!visible)
            return
        const back = wanted.length > 0 ? all.findIndex(s => s.shotId === wanted) : -1
        if (back >= 0) {
            wanted = ""
            go(back)
        } else if (all.length === 0)
            close()
        else if (index < 0)
            go(Math.min(place, all.length - 1))
        else
            place = index
    }
    onClosed: {
        if (undoTokens.length > 0)
            undoLeft(undoName, undoCount, undoTokens)
        forgetUndo()
        wanted = ""
        const done = whenDone
        const last = shotId
        whenDone = null
        live = false
        if (done && last.length > 0)
            done(last)
    }

    // A picture shown on its own only fades: it is the page, not a panel over it.
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal }
    }
    exit: DialogExit {}

    T.Overlay.modal: Item {}

    background: Rectangle {
        color: Theme.viewer
    }

    contentItem: Item {
        id: stage
        focus: true
        // Left and Right step through the pictures; a controller's pad sends them here too.
        readonly property bool padArrows: true

        Accessible.role: Accessible.Dialog
        Accessible.name: box.shot ? qsTr("Screenshot %1").arg(box.shot.name) : ""

        // LB and RB on a controller step through the pictures from anywhere in here.
        function padShoulder(step) {
            if (box.all.length < 2)
                return false
            box.step(step)
            return true
        }
        // The right stick moves a picture that is close up.
        function padScroll(x, y) {
            if (!box.closeUp)
                return false
            box.gliding = false
            box.moveTo(pan.x - x * 18, pan.y - y * 18)
            return true
        }

        Keys.onPressed: event => {
            // With the keyboard on a button the arrows go from button to button.
            if (stage.Window.activeFocusItem !== stage)
                return
            const middle = [frame.width / 2, frame.height / 2]
            switch (event.key) {
            case Qt.Key_Left: box.step(-1); break
            case Qt.Key_Right:
            case Qt.Key_Space: box.step(1); break
            case Qt.Key_Home: box.go(0); break
            case Qt.Key_End: box.go(box.all.length - 1); break
            case Qt.Key_Plus:
            case Qt.Key_Equal: box.zoomTo(box.zoom * 1.5, ...middle, true); break
            case Qt.Key_Minus: box.zoomTo(box.zoom / 1.5, ...middle, true); break
            case Qt.Key_0: box.zoomTo(1, ...middle, true); break
            case Qt.Key_Delete:
                if (!event.isAutoRepeat)
                    box.removeShot()
                break
            case Qt.Key_C:
                if (!(event.modifiers & Qt.ControlModifier) || !box.shot)
                    return
                box.shots.copy([box.shotId])
                break
            default: return
            }
            event.accepted = true
        }

        // Click on the dark surround closes.
        TapHandler {
            onTapped: box.close()
        }

        Item {
            id: frame
            anchors.fill: parent
            anchors.topMargin: 64
            anchors.bottomMargin: strip.visible ? 92 : 40
            clip: box.closeUp

            Item {
                id: pan
                width: parent.width
                height: parent.height
                scale: box.zoom

                Behavior on scale {
                    enabled: box.gliding
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic }
                }
                Behavior on x {
                    enabled: box.gliding
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic }
                }
                Behavior on y {
                    enabled: box.gliding
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic }
                }

                // The small version shows at once; the full file fades in over it.
                Image {
                    id: preview
                    anchors.centerIn: parent
                    width: full.paintedWidth > 0 ? full.paintedWidth : Math.min(full.width, full.height * 16 / 9)
                    height: full.paintedHeight > 0 ? full.paintedHeight : width * 9 / 16
                    source: box.shot ? box.shot.thumbnail : ""
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    visible: full.status !== Image.Ready
                }
                Image {
                    id: full
                    objectName: "lightboxImage"
                    // Room for the arrows beside it. Close up it goes under them, to the edges of the window.
                    anchors.fill: parent
                    anchors.leftMargin: 76
                    anchors.rightMargin: 76
                    source: box.visible && box.shot ? box.shot.file : ""
                    // As it is in the file once somebody goes closer, never more than the card can hold.
                    sourceSize: box.closeUp || wasClose ? Qt.size(7680, 4320) : Qt.size(2560, 1440)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    // Going closer reads it again; what is on screen stays until that is done.
                    retainWhileLoading: true
                    mipmap: true
                    opacity: status === Image.Ready || (status === Image.Loading && wasClose) ? 1 : 0

                    property bool wasClose: false
                    onSourceChanged: wasClose = false
                    Connections {
                        target: box
                        function onCloseUpChanged() {
                            if (box.closeUp)
                                full.wasClose = true
                        }
                    }

                    Behavior on opacity {
                        NumberAnimation { duration: Theme.normal }
                    }
                }
            }
            // On the picture a click does not close, a double click goes closer or back, and a drag moves it.
            MouseArea {
                objectName: "lightboxPicture"
                anchors.centerIn: parent
                width: Math.min(parent.width, preview.width * box.zoom)
                height: Math.min(parent.height, preview.height * box.zoom)
                cursorShape: box.closeUp ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor
                property point from
                property point start
                onPressed: mouse => {
                    from = mapToItem(frame, mouse.x, mouse.y)
                    start = Qt.point(pan.x, pan.y)
                }
                onPositionChanged: mouse => {
                    if (!box.closeUp)
                        return
                    const at = mapToItem(frame, mouse.x, mouse.y)
                    box.gliding = false
                    box.moveTo(start.x + at.x - from.x, start.y + at.y - from.y)
                }
                onDoubleClicked: mouse => {
                    const at = mapToItem(frame, mouse.x, mouse.y)
                    box.zoomTo(box.closeUp ? 1 : 2.5, at.x, at.y, true)
                }
            }
            WheelHandler {
                target: null
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: event => {
                    const at = point.position
                    box.zoomTo(box.zoom * Math.pow(1.0018, event.angleDelta.y), at.x, at.y, false)
                }
            }
        }

        Column {
            x: 24
            y: 16
            width: Math.max(0, parent.width - toolRow.width - 72)
            spacing: 2

            // Where it was taken says more than the file's name, which only repeats the date.
            Label {
                width: parent.width
                text: !box.shot ? "" : box.shot.world.length > 0 ? box.shot.world : InstanceWords.day(box.shot.taken)
                role: "title"
                color: Theme.onArt
            }
            Row {
                id: facts
                width: parent.width
                spacing: 16

                Label {
                    id: whenText
                    text: !box.shot ? "" : box.shot.world.length > 0 ? InstanceWords.day(box.shot.taken) : Format.ago(box.shot.taken)
                    role: "small"
                    color: Theme.onArtMuted
                }
                Label {
                    objectName: "shotCompany"
                    visible: box.company.length > 0
                    width: Math.min(implicitWidth, Math.max(0, facts.width - x))
                    text: visible ? qsTr("with %1").arg(StatsWords.named(box.company.map(p => p.name), 0)) : ""
                    role: "small"
                    color: Theme.onArtMuted
                    elide: Text.ElideRight
                }
                Label {
                    id: sizeText
                    visible: box.fullSize.width > 0
                    text: box.fullSize.width + " x " + box.fullSize.height
                    role: "small"
                    color: Theme.onArtMuted
                }
                Label {
                    width: Math.max(0, Math.min(implicitWidth, facts.width - x))
                    text: box.shot ? box.shot.name : ""
                    role: "small"
                    color: Theme.onArtMuted
                }
            }
        }

        Row {
            id: toolRow
            anchors.right: parent.right
            anchors.rightMargin: 16
            y: 14
            spacing: 6

            T.Button {
                id: coverButton
                objectName: "useAsCover"
                visible: stage.width > 760
                implicitHeight: Theme.controlHeight
                implicitWidth: coverRow.implicitWidth + 26
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                scale: down ? Theme.pressScale : 1
                onClicked: box.shots.useAsCover(box.shot)
                // Space alone presses a plain button.
                Keys.onReturnPressed: event => {
                    if (!event.isAutoRepeat)
                        coverButton.click()
                    event.accepted = true
                }
                Keys.onEnterPressed: event => {
                    if (!event.isAutoRepeat)
                        coverButton.click()
                    event.accepted = true
                }

                Behavior on scale {
                    NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
                }

                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Use as cover")

                contentItem: Item {
                    Row {
                        id: coverRow
                        anchors.centerIn: parent
                        spacing: 7
                        Icon {
                            name: "image"
                            size: 16
                            color: Theme.onArt
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: qsTr("Use as cover")
                            role: "strong"
                            color: Theme.onArt
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                background: Rectangle {
                    radius: Theme.radius
                    color: coverButton.down ? Theme.onArtWashDown : coverButton.hovered ? Theme.onArtWashHover : Theme.onArtWash

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }
                    FocusRing {
                        visible: coverButton.visualFocus
                    }
                }
            }
            IconButton {
                visible: !coverButton.visible
                iconName: "image"
                onImage: true
                tip: qsTr("Use as cover")
                onClicked: box.shots.useAsCover(box.shot)
            }
            IconButton {
                objectName: "lightboxStar"
                iconName: "star"
                onImage: true
                iconColor: box.starred ? Theme.warning : Theme.onArt
                tip: box.starred ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                onClicked: box.shots.favorite([box.shotId], !box.starred)
            }
            IconButton {
                objectName: "lightboxZoom"
                iconName: box.closeUp ? "zoom-out" : "zoom-in"
                onImage: true
                tip: box.closeUp ? qsTr("Show all of it") : qsTr("Look closer")
                onClicked: box.zoomTo(box.closeUp ? 1 : 2.5, frame.width / 2, frame.height / 2, true)
            }
            IconButton {
                iconName: "copy"
                onImage: true
                tip: qsTr("Copy")
                onClicked: box.shots.copy([box.shotId])
            }
            IconButton {
                iconName: "folder-down"
                onImage: true
                tip: qsTr("Save to a folder")
                onClicked: box.shots.saveTo([box.shotId])
            }
            IconButton {
                iconName: "folder-open"
                onImage: true
                tip: qsTr("Show in folder")
                onClicked: box.shots.showInFolder(box.shot)
            }
            IconButton {
                objectName: "lightboxDelete"
                iconName: "trash-2"
                onImage: true
                tip: qsTr("Delete")
                onClicked: box.removeShot()
            }
            Item {
                width: 8
                height: 1
            }
            IconButton {
                objectName: "lightboxClose"
                iconName: "x"
                onImage: true
                tip: qsTr("Close")
                shortcut: "Esc"
                onClicked: box.close()
            }
        }

        IconButton {
            objectName: "lightboxPrev"
            x: 18
            anchors.verticalCenter: frame.verticalCenter
            extent: 42
            iconSize: 20
            iconName: "chevron-left"
            onImage: true
            visible: box.all.length > 1
            tip: qsTr("Previous")
            onClicked: box.step(-1)
        }
        IconButton {
            objectName: "lightboxNext"
            anchors.right: parent.right
            anchors.rightMargin: 18
            anchors.verticalCenter: frame.verticalCenter
            extent: 42
            iconSize: 20
            iconName: "chevron-right"
            onImage: true
            visible: box.all.length > 1
            tip: qsTr("Next")
            onClicked: box.step(1)
        }

        Rectangle {
            objectName: "lightboxUndo"
            anchors.horizontalCenter: parent.horizontalCenter
            y: 72
            z: 2
            width: undoRow.implicitWidth + 24
            height: 44
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
            opacity: box.undoTokens.length > 0 ? 1 : 0
            visible: opacity > 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
            // A click beside the button is not one on the surround.
            MouseArea {
                anchors.fill: parent
            }
            Row {
                id: undoRow
                anchors.centerIn: parent
                spacing: 10
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    // Keeps what it said while it fades.
                    property int many: 1
                    readonly property int now: box.undoCount
                    onNowChanged: if (now > 0) many = now
                    text: many > 1 ? (Qt.platform.os === "windows" ? qsTr("Moved %Ln screenshots to the recycle bin", "", many) : qsTr("Moved %Ln screenshots to the trash", "", many))
                        : (Qt.platform.os === "windows" ? qsTr("Moved to the recycle bin") : qsTr("Moved to the trash"))
                }
                Button {
                    size: "sm"
                    text: qsTr("Undo")
                    onClicked: box.undoRemove()
                }
            }
        }

        // The ones beside it, to go to any of them at once.
        ListView {
            id: strip
            objectName: "lightboxStrip"
            visible: box.all.length > 1 && stage.height > 420
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            width: Math.min(parent.width - 260, Math.max(0, count * 76 - 6))
            height: 40
            orientation: ListView.Horizontal
            spacing: 6
            clip: true
            model: box.all
            currentIndex: box.index
            boundsBehavior: Flickable.StopAtBounds
            highlightRangeMode: ListView.ApplyRange
            preferredHighlightBegin: width / 2 - 35
            preferredHighlightEnd: width / 2 + 35
            highlightMoveDuration: Theme.normal
            keyNavigationEnabled: false
            cacheBuffer: 200

            WheelHandler {
                target: null
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: event => {
                    const d = event.pixelDelta.x || event.pixelDelta.y || (event.angleDelta.y || event.angleDelta.x)
                    strip.contentX = Math.max(strip.originX, Math.min(strip.originX + Math.max(0, strip.contentWidth - strip.width), strip.contentX - d))
                }
            }

            delegate: Item {
                id: small
                required property var modelData
                required property int index
                readonly property bool here: index === box.index

                width: 70
                height: 40
                opacity: here || smallHover.hovered ? 1 : 0.5

                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Screenshot, %1").arg(Format.ago(modelData.taken))
                Accessible.onPressAction: box.go(index)

                Behavior on opacity {
                    NumberAnimation { duration: Theme.fast }
                }

                Cover {
                    anchors.fill: parent
                    radius: Theme.radiusSm
                    source: small.modelData.thumbnail
                    decodeSize: Qt.size(384, 216)
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusSm
                    color: "transparent"
                    border.width: small.here ? 2 : 0
                    border.color: Theme.onArt
                }
                HoverHandler {
                    id: smallHover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: box.go(small.index)
                }
            }
        }
        Label {
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.bottom: parent.bottom
            anchors.bottomMargin: strip.visible ? 32 : 14
            text: (box.index + 1) + " / " + box.all.length
            role: "meta"
            tabular: true
            color: Theme.onArtMuted
        }
    }
}

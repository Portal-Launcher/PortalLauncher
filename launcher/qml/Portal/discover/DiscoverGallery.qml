import QtQuick
import Portal
import Portal.Backend

// The gallery tab: every picture the author added and the videos of the description, as a grid of thumbnails. The ones
// that move do, while they are in sight.
// Pressing one opens it large.
GridView {
    id: gallery

    property var project: null
    property var items: []
    property int gutter: 28

    signal opened(var items, int index)

    // Nothing plays behind another page, in a minimized window or beside a running game.
    readonly property bool seen: visible && !Pace.asleep && Window.visibility !== Window.Minimized && Window.visibility !== Window.Hidden
    readonly property int gap: 16
    readonly property int across: width >= 960 ? 3 : width >= 600 ? 2 : 1
    readonly property real tileWidth: Math.floor((width - gutter * 2 - gap * (across - 1)) / across)
    readonly property real tileImage: Math.round(tileWidth * 9 / 16)

    clip: true
    leftMargin: gutter
    topMargin: 4
    bottomMargin: 40
    cellWidth: tileWidth + gap
    cellHeight: tileImage + 72 + gap
    model: project ? items : 0
    boundsBehavior: Flickable.StopAtBounds
    cacheBuffer: 400
    activeFocusOnTab: true
    keyNavigationEnabled: true

    Accessible.role: Accessible.List
    Accessible.name: qsTr("Gallery")

    Keys.onReturnPressed: if (currentIndex >= 0) opened(items, currentIndex)
    Keys.onEnterPressed: if (currentIndex >= 0) opened(items, currentIndex)
    Keys.onSpacePressed: if (currentIndex >= 0) opened(items, currentIndex)

    SmoothWheel {
        flickable: gallery
    }

    // Tabbing back in after scrolling with the wheel brings the current picture into view.
    onActiveFocusChanged: if (activeFocus && currentIndex >= 0) positionViewAtIndex(currentIndex, GridView.Contain)

    ScrollBar.vertical: ScrollBar {}

    // Waiting for the page to arrive.
    Row {
        visible: gallery.project === null
        x: gallery.gutter
        y: 4
        spacing: gallery.gap

        Repeater {
            model: gallery.project === null ? gallery.across : 0

            Skeleton {
                width: gallery.tileWidth
                height: gallery.tileImage
                radius: Theme.radiusLg
            }
        }
    }

    delegate: Item {
        id: shot

        required property var modelData
        required property int index

        readonly property bool video: modelData.kind === "video"
        readonly property string words: modelData.title !== "" ? modelData.title : video ? qsTr("Video") : ""
        readonly property bool inSight: y + height > gallery.contentY && y < gallery.contentY + gallery.height
        readonly property bool hot: hover.hovered || (GridView.isCurrentItem && gallery.activeFocus)

        width: gallery.tileWidth
        height: gallery.cellHeight - gallery.gap

        Accessible.role: Accessible.Button
        Accessible.name: words
        Accessible.description: modelData.description
        Accessible.onPressAction: gallery.opened(gallery.items, shot.index)

        HoverHandler {
            id: hover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            onTapped: {
                gallery.currentIndex = shot.index
                gallery.opened(gallery.items, shot.index)
            }
        }

        Cover {
            id: art
            width: parent.width
            height: gallery.tileImage
            source: shot.modelData.url
            pixelated: true
            decodeSize: Qt.size(384, 216)
            zoom: shot.hot ? Theme.artZoom : 1.0
            dim: shot.hot ? 0 : 0.06

            Behavior on zoom {
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        // The still picture stays under it until the first frame is there.
        MovingPicture {
            objectName: "galleryMoving-" + shot.index
            width: art.width
            height: art.height
            crop: true
            visible: frames > 0
            file: art.ready && !shot.video && !Theme.reduceMotion ? Discover.movingFile(shot.modelData.url) : ""
            running: shot.inSight && gallery.seen && !Theme.reduceMotion

            layer.enabled: frames > 0
            layer.effect: ShaderEffect {
                readonly property real zoom: art.zoom
                readonly property real scrim: 0
                readonly property real scrimFrom: 0
                readonly property real scrimTo: 1
                readonly property color scrimTone: "black"
                readonly property real dim: art.dim
                readonly property vector2d size: Qt.vector2d(width, height)
                readonly property vector2d crop: Qt.vector2d(1, 1)
                readonly property vector4d radii: Qt.vector4d(Theme.radiusLg, Theme.radiusLg, Theme.radiusLg, Theme.radiusLg)
                fragmentShader: "../shaders/cover.frag.qsb"
            }
        }
        Rectangle {
            visible: shot.video
            x: (art.width - width) / 2
            y: (art.height - height) / 2
            width: 52
            height: 52
            radius: 26
            color: Theme.alpha(Theme.obsidian, shot.hot ? 0.86 : 0.7)

            Icon {
                anchors.centerIn: parent
                name: "play"
                size: 22
                color: Theme.onArt
            }
        }
        Rectangle {
            width: art.width
            height: art.height
            radius: Theme.radiusLg
            color: "transparent"
            border.width: 1
            border.color: shot.hot ? Theme.lineStrong : Theme.line
        }
        FocusRing {
            width: art.width
            height: art.height
            visible: shot.GridView.isCurrentItem && gallery.activeFocus
            ringRadius: Theme.radiusLg
        }
        Label {
            y: art.height + 10
            width: parent.width
            text: shot.words
            role: "strong"
        }
        Label {
            y: art.height + 30
            width: parent.width
            height: 30
            text: shot.modelData.description
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }
    }
}

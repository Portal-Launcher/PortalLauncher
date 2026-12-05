import QtQuick
import Portal
import Portal.Backend

// The gallery tab: every picture the author added, as a grid of thumbnails.
// Pressing one opens it large.
GridView {
    id: gallery

    property var project: null
    property int gutter: 28

    signal opened(var items, int index)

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
    model: project ? project.gallery : 0
    boundsBehavior: Flickable.StopAtBounds
    cacheBuffer: 400
    activeFocusOnTab: true
    keyNavigationEnabled: true

    Accessible.role: Accessible.List
    Accessible.name: qsTr("Gallery")

    Keys.onReturnPressed: if (currentIndex >= 0) opened(project.gallery, currentIndex)
    Keys.onEnterPressed: if (currentIndex >= 0) opened(project.gallery, currentIndex)
    Keys.onSpacePressed: if (currentIndex >= 0) opened(project.gallery, currentIndex)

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

        readonly property bool hot: hover.hovered || (GridView.isCurrentItem && gallery.activeFocus)

        width: gallery.tileWidth
        height: gallery.cellHeight - gallery.gap

        Accessible.role: Accessible.Button
        Accessible.name: modelData.title
        Accessible.description: modelData.description
        Accessible.onPressAction: gallery.opened(gallery.project.gallery, shot.index)

        HoverHandler {
            id: hover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            onTapped: {
                gallery.currentIndex = shot.index
                gallery.opened(gallery.project.gallery, shot.index)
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
            text: shot.modelData.title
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

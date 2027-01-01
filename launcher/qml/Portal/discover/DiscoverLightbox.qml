import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// A picture or a video shown large over the page. Arrow keys move through the
// set; Esc, the mouse's Back or a click outside it closes it.
T.Popup {
    id: box

    // [{ url, title, description }], and for a video what Discovery::videosIn says
    property var items: []
    property int index: 0

    readonly property var current: index >= 0 && index < items.length ? items[index] : null

    readonly property bool video: current !== null && current.kind === "video"
    readonly property string title: !current ? "" : current.title !== "" ? current.title : video ? qsTr("Video") : ""
    // Without motion nothing starts by itself.
    property bool asked: false
    // The video's file is in a format that cannot be played here.
    property bool unplayable: false
    readonly property bool inside: Settings.has.webPages !== false
    readonly property string movingFile: visible && !video && picture.status === Image.Ready ? Discover.movingFile(current.url) : ""
    readonly property bool waits: Theme.reduceMotion && !asked && !unplayable && (video || movingFile !== "")
    onCurrentChanged: {
        asked = false
        unplayable = false
    }

    function show(list, at) {
        items = list
        index = Math.max(0, Math.min(list.length - 1, at))
        open()
    }

    function step(by) {
        if (items.length > 1)
            index = (index + by + items.length) % items.length
    }

    // For scripted runs.
    function probe() {
        return { index: index, video: video, url: current ? String(current.url) : "", frames: moving.frames, playing: player.status === Loader.Ready, unplayable: unplayable, waits: waits }
    }

    parent: T.Overlay.overlay
    x: 0
    y: 0
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    modal: true
    focus: true
    padding: 0
    closePolicy: T.Popup.CloseOnEscape

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast }
    }

    T.Overlay.modal: Rectangle {
        color: Theme.alpha(Theme.obsidian, 0.94)
    }

    background: Item {}

    contentItem: Item {
        focus: true
        Keys.onLeftPressed: box.step(-1)
        Keys.onRightPressed: box.step(1)
        // A controller's pad goes through the pictures too, as do LB and RB from its buttons.
        readonly property bool padArrows: true
        function padShoulder(by) {
            box.step(by)
            return true
        }
        Accessible.role: Accessible.Dialog
        Accessible.name: box.title !== "" ? box.title : qsTr("Picture")

        // A video has the keyboard while it is used.
        Shortcut {
            sequence: "Esc"
            enabled: box.opened && box.video
            onActivated: box.close()
        }

        // A click anywhere but on a control closes it.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.BackButton
            onClicked: box.close()
        }

        Item {
            id: stage
            readonly property bool seen: !Pace.asleep && Window.visibility !== Window.Minimized && Window.visibility !== Window.Hidden
            anchors.fill: parent
            anchors.leftMargin: 96
            anchors.rightMargin: 96
            anchors.topMargin: 72
            anchors.bottomMargin: 112

            Image {
                id: picture
                anchors.fill: parent
                source: box.current ? box.current.url : ""
                fillMode: Image.PreserveAspectFit
                smooth: implicitWidth >= paintedWidth
                asynchronous: true
                cache: true
            }
            MovingPicture {
                id: moving
                objectName: "lightboxMoving"
                anchors.centerIn: parent
                width: picture.paintedWidth
                height: picture.paintedHeight
                visible: frames > 0
                file: box.waits ? "" : box.movingFile
                running: box.visible && stage.seen
            }
            Loader {
                id: player
                readonly property real wide: Math.min(stage.width, stage.height * 16 / 9)
                anchors.centerIn: parent
                width: Math.round(wide)
                height: Math.round(wide * 9 / 16)
                active: box.visible && box.video && box.inside && !box.waits && !box.unplayable && stage.seen
                asynchronous: true
                source: "DiscoverVideo.qml"
                onLoaded: {
                    item.video = Qt.binding(() => box.current)
                    item.failed.connect(() => { box.unplayable = true })
                }
            }
            Spinner {
                anchors.centerIn: parent
                size: 28
                running: picture.status === Image.Loading && box.visible
                visible: running
            }
            // Absorbs clicks on the picture itself.
            MouseArea {
                visible: !box.video
                anchors.centerIn: parent
                width: picture.paintedWidth
                height: picture.paintedHeight
            }
            Column {
                anchors.centerIn: parent
                spacing: 14
                visible: box.waits || box.video && (box.unplayable || !box.inside)

                Label {
                    visible: box.unplayable
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("This video can't be played here.")
                    color: Theme.onArt
                }
                Button {
                    objectName: "lightboxPlay"
                    anchors.horizontalCenter: parent.horizontalCenter
                    onArt: true
                    iconName: box.video && (box.unplayable || !box.inside) ? "external-link" : "play"
                    text: box.video && (box.unplayable || !box.inside) ? qsTr("Open in browser") : qsTr("Play")
                    onClicked: {
                        if (box.video && (box.unplayable || !box.inside))
                            App.openExternal(box.current.page)
                        else
                            box.asked = true
                    }
                }
            }
        }

        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 36
            width: Math.min(parent.width - 192, 720)
            spacing: 4

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: box.title
                role: "title"
                color: Theme.onArt
            }
            Label {
                visible: text.length > 0
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: box.current ? box.current.description : ""
                color: Theme.alpha(Theme.onArt, 0.7)
            }
        }

        Label {
            x: 28
            y: 28
            text: box.items.length > 1 ? qsTr("%1 of %2").arg(box.index + 1).arg(box.items.length) : ""
            role: "meta"
            tabular: true
            color: Theme.alpha(Theme.onArt, 0.7)
        }

        IconButton {
            objectName: "lightboxBrowser"
            visible: box.video
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: 20
            anchors.rightMargin: 64
            onImage: true
            iconName: "external-link"
            iconColor: Theme.onArt
            tip: qsTr("Open in browser")
            onClicked: App.openExternal(box.current.page)
        }
        IconButton {
            objectName: "lightboxClose"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 20
            onImage: true
            iconName: "x"
            iconColor: Theme.onArt
            tip: qsTr("Close")
            shortcut: "Esc"
            onClicked: box.close()
        }
        IconButton {
            objectName: "lightboxPrevious"
            visible: box.items.length > 1
            anchors.left: parent.left
            anchors.leftMargin: 24
            anchors.verticalCenter: parent.verticalCenter
            extent: 44
            onImage: true
            iconName: "chevron-left"
            iconColor: Theme.onArt
            tip: qsTr("Previous")
            onClicked: box.step(-1)
        }
        IconButton {
            objectName: "lightboxNext"
            visible: box.items.length > 1
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.verticalCenter: parent.verticalCenter
            extent: 44
            onImage: true
            iconName: "chevron-right"
            iconColor: Theme.onArt
            tip: qsTr("Next")
            onClicked: box.step(1)
        }
    }
}

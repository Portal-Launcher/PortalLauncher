import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// A screenshot at full size over the whole window. Left and Right step
// through the gallery, Esc closes.
T.Popup {
    id: box

    property var shots: null             // InstanceScreenshots
    property int index: 0
    readonly property var all: shots ? shots.all : []
    readonly property var shot: index >= 0 && index < all.length ? all[index] : null

    function show(i) {
        index = Math.max(0, Math.min(all.length - 1, i))
        open()
    }

    function step(delta) {
        if (all.length === 0)
            return
        index = (index + delta + all.length) % all.length
    }

    parent: T.Overlay.overlay
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    padding: 0
    modal: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape

    onAllChanged: {
        if (all.length === 0)
            close()
        else if (index >= all.length)
            index = all.length - 1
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

        Keys.onPressed: event => {
            // With the keyboard on a button the arrows go from button to button.
            if (stage.Window.activeFocusItem !== stage)
                return
            switch (event.key) {
            case Qt.Key_Left: box.step(-1); break
            case Qt.Key_Right:
            case Qt.Key_Space: box.step(1); break
            case Qt.Key_Home: box.index = 0; break
            case Qt.Key_End: box.index = box.all.length - 1; break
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
            anchors.bottomMargin: 56
            anchors.leftMargin: 76
            anchors.rightMargin: 76

            // The small version shows at once; the full file fades in over it.
            Image {
                id: preview
                anchors.centerIn: parent
                width: full.paintedWidth > 0 ? full.paintedWidth : Math.min(parent.width, parent.height * 16 / 9)
                height: full.paintedHeight > 0 ? full.paintedHeight : width * 9 / 16
                source: box.shot ? box.shot.thumbnail : ""
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                visible: full.status !== Image.Ready
            }
            Image {
                id: full
                objectName: "lightboxImage"
                anchors.fill: parent
                source: box.visible && box.shot ? box.shot.file : ""
                sourceSize: Qt.size(2560, 1440)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                opacity: status === Image.Ready ? 1 : 0

                Behavior on opacity {
                    NumberAnimation { duration: Theme.normal }
                }
            }
            // Swallow clicks on the picture so only the surround closes.
            MouseArea {
                anchors.centerIn: parent
                width: preview.width
                height: preview.height
            }
        }

        Column {
            x: 24
            y: 16
            width: parent.width - toolRow.width - 72
            spacing: 2

            Label {
                width: parent.width
                text: box.shot ? box.shot.name : ""
                role: "title"
                color: Theme.onArt
            }
            Label {
                width: parent.width
                text: box.shot ? InstanceWords.day(box.shot.taken) + (box.shot.world.length > 0 ? "  /  " + box.shot.world : "") + "  /  " + box.shot.width + " x " + box.shot.height : ""
                role: "small"
                color: Theme.onArtMuted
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
                implicitHeight: Theme.controlHeight
                implicitWidth: coverRow.implicitWidth + 26
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                scale: down ? Theme.pressScale : 1
                onClicked: box.shots.useAsCover(box.shot)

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
                iconName: "copy"
                onImage: true
                tip: qsTr("Copy")
                onClicked: box.shots.copy(box.shot)
            }
            IconButton {
                iconName: "external-link"
                onImage: true
                tip: qsTr("Open the file")
                onClicked: box.shots.open(box.shot)
            }
            IconButton {
                objectName: "lightboxDelete"
                iconName: "trash-2"
                onImage: true
                tip: qsTr("Delete")
                onClicked: box.shots.remove(box.shot)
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

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            text: (box.index + 1) + " / " + box.all.length
            role: "meta"
            color: Theme.onArtMuted
        }
    }
}

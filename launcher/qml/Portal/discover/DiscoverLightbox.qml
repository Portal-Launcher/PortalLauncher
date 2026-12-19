import QtQuick
import QtQuick.Templates as T
import Portal

// A picture shown large over the page. Arrow keys move through the set, Esc or
// a click outside the picture closes it.
T.Popup {
    id: box

    // [{ url, title, description }]
    property var items: []
    property int index: 0

    readonly property var current: index >= 0 && index < items.length ? items[index] : null

    function show(list, at) {
        items = list
        index = Math.max(0, Math.min(list.length - 1, at))
        open()
    }

    function step(by) {
        if (items.length > 1)
            index = (index + by + items.length) % items.length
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
        Accessible.name: box.current ? box.current.title : qsTr("Picture")

        // A click anywhere but on a control closes it.
        MouseArea {
            anchors.fill: parent
            onClicked: box.close()
        }

        Item {
            id: stage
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
            Spinner {
                anchors.centerIn: parent
                size: 28
                running: picture.status === Image.Loading && box.visible
                visible: running
            }
            // Absorbs clicks on the picture itself.
            MouseArea {
                anchors.centerIn: parent
                width: picture.paintedWidth
                height: picture.paintedHeight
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
                text: box.current ? box.current.title : ""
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
            tip: qsTr("Previous picture")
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
            tip: qsTr("Next picture")
            onClicked: box.step(1)
        }
    }
}

import QtQuick
import QtQuick.Templates as T
import Portal

// Centered modal. Put the body in the default slot and buttons in `actions`.
T.Popup {
    id: dialog

    property string title
    property string subtitle
    property alias actions: actionRow.data
    default property alias body: bodyColumn.data
    // What one has to know before pressing a button. It stays above them while the body scrolls.
    property alias foot: footColumn.data
    property bool dismissable: true

    // The window's room. A dialog is made before it has a window, and for that moment there is no parent to ask.
    readonly property real roomWide: parent ? parent.width : 1280
    readonly property real roomHigh: parent ? parent.height : 800

    parent: T.Overlay.overlay
    x: Math.round((roomWide - width) / 2)
    y: Math.round((roomHigh - height) / 2)
    width: Math.min(480, roomWide - 48)
    implicitHeight: Math.min(layout.implicitHeight, roomHigh - 48)
    modal: true
    focus: true
    padding: 0
    closePolicy: dismissable ? T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside : T.Popup.NoAutoClose

    enter: PopupEnter {}
    exit: DialogExit {}

    // Back to what opened it when it closes, not to the top of the window.
    readonly property FocusReturn keeper: FocusReturn { popup: dialog }
    onAboutToShow: keeper.take()
    onClosed: keeper.give()

    T.Overlay.modal: Rectangle {
        color: Theme.scrim

        Behavior on opacity {
            NumberAnimation { duration: Theme.normal }
        }
    }

    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 24
            radius: panel.radius
            blur: 60
            color: Theme.shadowHigh
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusXl
            color: Theme.surface
            border.width: 1
            border.color: Theme.line
        }
    }

    contentItem: Item {
        id: content
        // Named after the dialog, so a scripted check can find what is in it.
        objectName: dialog.objectName.length > 0 ? dialog.objectName + "Body" : ""

        implicitHeight: layout.implicitHeight

        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title

        // Tabbing into a field below the fold scrolls it into view.
        function reveal(item) {
            if (!item)
                return
            let inside = item.parent
            while (inside && inside !== bodyColumn)
                inside = inside.parent
            if (!inside || bodyColumn.height <= bodyFlick.height)
                return
            const top = item.mapToItem(bodyColumn, 0, 0).y
            const bottom = top + item.height
            const room = bodyColumn.height - bodyFlick.height
            if (top < bodyFlick.contentY)
                bodyFlick.contentY = Math.max(0, top - 12)
            else if (bottom > bodyFlick.contentY + bodyFlick.height)
                bodyFlick.contentY = Math.min(room, bottom - bodyFlick.height + 12)
        }

        readonly property var window: Window.window

        Connections {
            target: dialog.visible ? content.window : null
            function onActiveFocusItemChanged() {
                content.reveal(content.window.activeFocusItem)
            }
        }

        Column {
            id: layout
            width: parent.width
            topPadding: 28
            bottomPadding: 24

            // The room the body has once the title and the buttons are in place.
            readonly property real bodyRoom: Math.max(120, dialog.roomHigh - 48 - topPadding - bottomPadding - titleBlock.height - bodyGap.height - footBlock.height - actionGap.height - actionRow.height)

            Item {
                id: titleBlock
                width: parent.width
                height: titleColumn.height

                Column {
                    id: titleColumn
                    x: 28
                    width: parent.width - 56 - (dialog.dismissable ? 28 : 0)
                    spacing: 6

                    // In sentence case, as it often carries a name; as large as a small window lets it be.
                    Label {
                        width: parent.width
                        text: dialog.title
                        role: "heading"
                        font.pixelSize: dialog.width >= 420 ? 24 : 20
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        visible: dialog.subtitle.length > 0
                        width: parent.width
                        text: dialog.subtitle
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
                IconButton {
                    visible: dialog.dismissable
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    y: -10
                    iconName: "x"
                    tip: qsTr("Close")
                    onClicked: dialog.close()
                }
            }

            Item {
                id: bodyGap
                width: 1
                height: bodyColumn.height > 0 ? 20 : 0
            }

            // A body taller than the window scrolls; the title and the buttons stay put.
            Flickable {
                id: bodyFlick
                readonly property bool more: contentY + height < contentHeight - 1
                width: parent.width
                height: Math.min(bodyColumn.height, layout.bodyRoom)
                contentWidth: width
                contentHeight: bodyColumn.height
                clip: height < bodyColumn.height
                interactive: bodyColumn.height > height
                boundsBehavior: Flickable.StopAtBounds

                ScrollBar.vertical: ScrollBar {}
                SmoothWheel {
                    flickable: bodyFlick
                }

                Column {
                    id: bodyColumn
                    x: 28
                    width: bodyFlick.width - 56
                    spacing: 12
                }
                // The last line goes out softly where more comes below it, so half a sentence does not look like all of it.
                Rectangle {
                    parent: bodyFlick
                    z: 1
                    anchors.bottom: parent.bottom
                    x: 1
                    width: parent.width - 2
                    height: 44
                    opacity: bodyFlick.more ? 1 : 0
                    visible: opacity > 0
                    gradient: Gradient {
                        GradientStop { position: 0; color: Theme.alpha(Theme.surface, 0) }
                        GradientStop { position: 1; color: Theme.surface }
                    }

                    Behavior on opacity {
                        NumberAnimation { duration: Theme.fast }
                    }
                }
            }

            Item {
                id: footBlock
                readonly property bool used: footColumn.visibleChildren.length > 0
                width: parent.width
                height: used ? footColumn.height + 28 : 0

                // Also says that the body goes on below.
                Rectangle {
                    visible: footBlock.used || bodyFlick.more
                    x: 28
                    y: footBlock.used ? 14 : 0
                    width: parent.width - 56
                    height: 1
                    color: Theme.line
                }
                Column {
                    id: footColumn
                    x: 28
                    y: 28
                    width: parent.width - 56
                    spacing: 8
                }
            }

            Item {
                id: actionGap
                width: 1
                height: actionRow.children.length > 0 ? 22 : 0
            }

            // One line, and another below it when the words are long or the window is narrow.
            Flow {
                id: actionRow
                readonly property real oneLine: {
                    let wide = 0
                    for (const one of children)
                        wide += one.visible ? one.width + (wide > 0 ? spacing : 0) : 0
                    return wide
                }
                anchors.right: parent.right
                anchors.rightMargin: 28
                width: Math.min(Math.ceil(oneLine), parent.width - 56)
                spacing: 8
            }
        }
    }
}

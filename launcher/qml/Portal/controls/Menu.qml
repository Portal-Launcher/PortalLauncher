import QtQuick
import QtQuick.Templates as T
import Portal

T.Menu {
    id: menu

    // Beside its name when it opens from another menu.
    property string iconName: ""

    implicitWidth: Math.max(190, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    margins: 8
    padding: 5
    overlap: 2
    transformOrigin: T.Popup.TopLeft

    delegate: MenuItem {}

    // Back to what opened it when it closes, not to the top of the window.
    readonly property FocusReturn keeper: FocusReturn { popup: menu }
    onAboutToShow: keeper.take()
    onClosed: keeper.give()

    enter: PopupEnter {}
    exit: PopupExit {}

    contentItem: ListView {
        implicitHeight: contentHeight
        implicitWidth: {
            let w = 0
            for (let i = 0; i < count; i++) {
                const item = itemAtIndex(i)
                if (item)
                    w = Math.max(w, item.implicitWidth)
            }
            return w
        }
        model: menu.contentModel
        interactive: Window.window ? contentHeight + menu.topPadding + menu.bottomPadding > menu.height : false
        clip: true
        currentIndex: menu.currentIndex
        highlightMoveDuration: 0
    }

    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 10
            radius: panel.radius
            blur: 32
            spread: 0
            color: Theme.shadow
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
        }
    }
}

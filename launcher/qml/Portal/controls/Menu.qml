import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal

T.Menu {
    id: menu

    implicitWidth: Math.max(190, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    margins: 8
    padding: 5
    overlap: 2
    transformOrigin: T.Popup.TopLeft

    delegate: MenuItem {}

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
    }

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
        RectangularShadow {
            anchors.fill: panel
            offset.y: 10
            radius: panel.radius
            blur: 32
            spread: 0
            color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.22)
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

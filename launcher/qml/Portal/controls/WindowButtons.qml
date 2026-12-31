import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Minimize, maximize and close, for a window that draws its own title bar.
Row {
    id: buttons

    Repeater {
        model: App.customChrome ? [
            { icon: "minus", tip: qsTr("Minimize"), act: "min" },
            { icon: "square", tip: qsTr("Maximize"), act: "max" },
            { icon: "x", tip: qsTr("Close"), act: "close" }
        ] : []

        T.Button {
            id: chrome

            required property var modelData

            objectName: "chrome" + modelData.act.charAt(0).toUpperCase() + modelData.act.slice(1)
            width: 46
            height: buttons.height
            hoverEnabled: true
            focusPolicy: Qt.NoFocus

            Accessible.role: Accessible.Button
            Accessible.name: modelData.tip

            background: Rectangle {
                color: chrome.modelData.act === "close" ? (chrome.down ? Theme.closeDown : chrome.hovered ? Theme.closeHover : "transparent") : chrome.down ? Theme.pressed : chrome.hovered ? Theme.hover : "transparent"
            }
            contentItem: Item {
                Icon {
                    anchors.centerIn: parent
                    name: chrome.modelData.icon
                    size: chrome.modelData.act === "max" ? 11 : 15
                    color: chrome.hovered ? (chrome.modelData.act === "close" ? Theme.onArt : Theme.text) : Theme.textMuted
                }
            }
            onClicked: {
                const w = buttons.Window.window
                if (!w)
                    return
                if (modelData.act === "min")
                    w.showMinimized()
                else if (modelData.act === "max")
                    w.visibility === Window.Maximized ? w.showNormal() : w.showMaximized()
                else
                    w.close()
            }
        }
    }
}

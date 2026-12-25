import QtQuick
import Portal
import Portal.Backend

// The license Portal is released under, in full.
Dialog {
    id: dialog

    objectName: "licenseDialog"
    width: Math.min(720, (parent ? parent.width : 720) - 48)
    title: qsTr("License")
    subtitle: qsTr("Portal Launcher is released under the GNU General Public License, version 3. It also includes the notices of the projects it is built from.")

    Rectangle {
        width: parent.width
        height: Math.max(200, Math.min(520, (dialog.parent ? dialog.parent.height : 700) - 260))
        radius: Theme.radius
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line

        // The text has the controller: Up and Down scroll it.
        FocusRing {
            visible: scroller.activeFocus && Pad.active
            ringRadius: Theme.radius
        }

        Flickable {
            id: scroller
            objectName: "licenseScroll"
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            contentWidth: width
            contentHeight: body.height + 28
            boundsBehavior: Flickable.StopAtBounds
            focus: true
            // Up from Close comes back to the text.
            activeFocusOnTab: true

            // At either end the arrow goes on, so Down from the last line reaches Close.
            Keys.onDownPressed: event => {
                const most = Math.max(0, contentHeight - height)
                event.accepted = contentY < most - 0.5
                if (event.accepted)
                    contentY = Math.min(most, contentY + 60)
            }
            Keys.onUpPressed: event => {
                event.accepted = contentY > 0.5
                if (event.accepted)
                    contentY = Math.max(0, contentY - 60)
            }

            SmoothWheel {
                flickable: scroller
            }
            ScrollBar.vertical: ScrollBar {}

            Label {
                id: body
                x: 16
                y: 14
                width: parent.width - 36
                text: Settings.licenseText()
                textFormat: Text.MarkdownText
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
                linkColor: Theme.accentText
                onLinkActivated: link => App.openExternal(link)

                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("License text")
            }
        }
    }

    actions: [
        Button {
            variant: "primary"
            text: qsTr("Close")
            onClicked: dialog.close()
        }
    ]
}

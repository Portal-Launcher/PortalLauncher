import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// The send-off: what setup did, the one shortcut worth knowing, and the way
// through. Pressing the shortcut itself also works, and lands in the palette.
SetupStep {
    id: step

    bare: true
    footer: false

    readonly property real underPortal: host.portal.centerY + host.portal.frameHeight / 2
    readonly property string receipt: {
        const parts = []
        if (Setup.account)
            parts.push(qsTr("Signed in as %1.").arg(Setup.account.name))
        const bringing = Setup.importer
        if (bringing.importState === "done" && bringing.importResult && bringing.importResult.imported > 0)
            parts.push(Format.count(bringing.importResult.imported, qsTr("1 instance brought in."), qsTr("%1 instances brought in.")))
        else if (bringing.importState === "running")
            parts.push(qsTr("Your instances are still coming in."))
        if (Setup.firstPlayed && Setup.first)
            parts.push(qsTr("%1 is starting.").arg(Setup.first.name))
        else if (Setup.firstState === "ready" && Setup.first)
            parts.push(qsTr("%1 is ready to play.").arg(Setup.first.name))
        else if (Setup.firstState === "downloading" && Setup.first)
            parts.push(qsTr("%1 is still downloading.").arg(Setup.first.name))
        if (!Setup.account)
            parts.push(qsTr("Sign in from the sidebar when you want to play."))
        return parts.join(" ")
    }

    function primary() {
        host.leave(false)
    }

    // The flow centers the portal and this text as one block.
    readonly property real textHeight: block.height
    readonly property var keepClear: [Qt.rect(block.x - 12, block.y - 8, block.width + 24, block.height + 16)]

    Binding {
        target: step.host
        property: "doneText"
        value: step.textHeight
        restoreMode: Binding.RestoreNone
    }

    Column {
        id: block
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(step.underPortal + (step.compact ? 0 : 8))
        width: Math.min(620, parent.width - 56)

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("All set")
            role: step.compact ? "display" : "hero"
            font.letterSpacing: step.compact ? 2 : 3
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: step.receipt
            role: "title"
            font.weight: Font.Normal
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.35
        }
        Item {
            width: 1
            height: step.compact ? 14 : 24
        }

        // The one thing to learn before going in.
        Panel {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, lesson.width + 44)
            height: Math.max(step.compact ? 76 : 88, lesson.height + 32)
            radius: Theme.radiusXl

            Row {
                id: lesson
                anchors.centerIn: parent
                spacing: 20

                SetupKeyHint {
                    anchors.verticalCenter: parent.verticalCenter
                    large: true
                    keys: ["Ctrl", "K"]
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3

                    Label {
                        text: qsTr("The one shortcut worth knowing")
                        role: "title"
                    }
                    Label {
                        text: qsTr("It finds any instance, page, setting or action. Try it now.")
                        color: Theme.textMuted
                    }
                }
            }
        }
        Item {
            width: 1
            height: step.compact ? 16 : 26
        }
        Button {
            objectName: "doneGo"
            anchors.horizontalCenter: parent.horizontalCenter
            variant: "primary"
            size: "lg"
            text: qsTr("Step through")
            trailingIconName: "arrow-right"
            focus: true
            onClicked: step.host.leave(false)

            SetupKeyHint {
                anchors.left: parent.right
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                keys: [qsTr("Enter")]
            }
        }
    }
}

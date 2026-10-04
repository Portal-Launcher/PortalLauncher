import QtQuick
import Portal
import Portal.Backend

// The first thing anyone sees: the portal, one line, one button. The portal
// itself is drawn by the flow, behind this, so it can open at the very end.
SetupStep {
    id: step

    bare: true
    footer: false

    function primary() {
        host.next()
    }

    readonly property real underPortal: host.portal.centerY + host.portal.frameHeight / 2
    // The flow centers the portal and this text as one block.
    readonly property real textHeight: block.height
    readonly property var keepClear: [Qt.rect(step.width / 2 - 200, block.y - 8, 400, block.height + 16)]

    Binding {
        target: step.host
        property: "welcomeText"
        value: step.textHeight
        restoreMode: Binding.RestoreNone
    }

    Column {
        id: block
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(step.underPortal + (step.compact ? 2 : 10))

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Portal"
            role: step.compact ? "display" : "hero"
            font.letterSpacing: step.compact ? 3 : 5
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("A minute of setup, then you play.")
            role: "title"
            font.weight: Font.Normal
            color: Theme.textMuted
        }
        Item {
            width: 1
            height: step.compact ? 18 : 26
        }
        Button {
            id: go
            objectName: "welcomeGo"
            anchors.horizontalCenter: parent.horizontalCenter
            variant: "primary"
            size: "lg"
            text: qsTr("Step through")
            trailingIconName: "arrow-right"
            focus: true
            onClicked: step.host.next()

            SetupKeyHint {
                anchors.left: parent.right
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                keys: [qsTr("Enter")]
            }
        }
    }

    // Language, already set from the system. Here in case that guess is wrong,
    // and only once the launcher knows more than one.
    Row {
        x: 16
        y: 9
        spacing: 8
        visible: Settings.languages.length > 1

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "globe"
            size: 15
            color: Theme.textDim
        }
        Select {
            id: language
            objectName: "languageSelect"
            width: 190
            model: Settings.languages.map(l => l.name)
            searchable: true
            Accessible.name: qsTr("Language: %1").arg(displayText)
            onActivated: index => Settings.language = Settings.languages[index].code

            Binding {
                target: language
                property: "currentIndex"
                value: Math.max(0, Settings.languages.findIndex(l => l.code === Settings.language))
            }
        }
    }
}

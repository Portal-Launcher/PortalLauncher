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

    Column {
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

    // Language, already set from the system. Here in case that guess is wrong.
    Row {
        x: 16
        y: 9
        spacing: 8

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
            model: Setup.languages.map(l => l.name)
            Accessible.name: qsTr("Language: %1").arg(displayText)
            onActivated: index => Setup.language = Setup.languages[index].code
            Component.onCompleted: console.log("select", count, currentIndex, currentText, displayText, JSON.stringify(model))
            onCountChanged: console.log("select count", count, currentIndex, currentText, displayText)
        }
        Select {
            width: 100
            model: ["a", "b"]
            Component.onCompleted: console.log("selectA", count, currentIndex, currentText, displayText)
        }
        Select {
            width: 100
            model: Setup.languages.map(l => l.name)
            Component.onCompleted: console.log("selectB", count, currentIndex, currentText, displayText)
            onCountChanged: console.log("selectB count", count, currentIndex, currentText, displayText)

            Binding {
                target: language
                property: "currentIndex"
                value: Math.max(0, Setup.languages.findIndex(l => l.code === Setup.language))
            }
        }
    }
}

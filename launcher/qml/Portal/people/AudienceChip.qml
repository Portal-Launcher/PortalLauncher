import QtQuick
import Portal

// Who sees one part of your profile, beside that part, and the way to change it. "Everyone" is said in full before
// it is taken: `askEveryone` goes out instead of `picked`.
Button {
    id: chip

    property string audience: "friends"
    property string usual: ""      // what most parts are set to: this one stands out only where it differs
    property string about          // what the part is called in a sentence: "your hours"

    signal picked(string audience)
    signal askEveryone()

    readonly property var words: ({ nobody: qsTr("Only you"), friends: qsTr("Friends"), everyone: qsTr("Everyone") })
    readonly property var icons: ({ nobody: "lock", friends: "users", everyone: "globe" })

    size: "sm"
    variant: "ghost"
    iconName: icons[audience] || "users"
    trailingIconName: "chevron-down"
    opacity: usual === audience && !hovered && !activeFocus && enabled ? 0.72 : 1
    text: words[audience] || ""
    tip: qsTr("Who sees %1").arg(about)
    Accessible.name: qsTr("Who sees %1: %2").arg(about).arg(text)
    onClicked: choices.popup(chip, chip.width - 220, chip.height + 4)

    LazyMenu {
        id: choices
        prebuild: false
        menu: Menu {
            id: menu
            width: 220

            MenuItem {
                objectName: "audienceNobody"
                text: qsTr("Only you")
                iconName: chip.audience === "nobody" ? "check" : "lock"
                onTriggered: if (chip.audience !== "nobody") chip.picked("nobody")
            }
            MenuItem {
                objectName: "audienceFriends"
                text: qsTr("Friends")
                iconName: chip.audience === "friends" ? "check" : "users"
                onTriggered: if (chip.audience !== "friends") chip.picked("friends")
            }
            MenuItem {
                objectName: "audienceEveryone"
                text: qsTr("Everyone")
                iconName: chip.audience === "everyone" ? "check" : "globe"
                onTriggered: if (chip.audience !== "everyone") chip.askEveryone()
            }
        }
    }
}

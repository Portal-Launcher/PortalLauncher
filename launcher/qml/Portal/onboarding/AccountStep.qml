import QtQuick
import Portal
import Portal.Backend

// Only for somebody who signed in with an account another PC of theirs has used: the game settings from there, and the
// instances, each one press away. Without either the flow leaves this step out.
SetupStep {
    id: step

    title: qsTr("From your other PC")
    lead: qsTr("This is on your account. Take what you want on this PC; the rest waits in your library.")
    bodyNatural: column.height

    readonly property bool brought: packs.brought > 0
    onBroughtChanged: if (brought) host.broughtSomething = true

    function primary() {
        host.next()
    }

    Column {
        id: column
        width: Math.min(parent.width, 760)
        spacing: step.compact ? 14 : 20

        OptionsOffer {}

        AccountPacks {
            id: packs
            objectName: "setupAccountPacks"
            width: parent.width
            heading: false
            most: 5
        }
        // Everything was fetched, or it went from the account meanwhile.
        Label {
            visible: packs.count === 0
            width: parent.width
            text: packs.brought > 0 ? qsTr("Everything your account has is in your library now.") : qsTr("No instances are waiting on your account.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }
}

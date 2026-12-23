import QtQuick
import Portal
import Portal.Backend

// In setup: another PC of the account shares its keys, sound, language and chat settings between its instances, and this
// PC doesn't yet. Asked once; "Not now" leaves the offer in Settings, under Sync.
Panel {
    id: offer

    // Pressed here, so what became of it stays to be read.
    property bool taken: false
    readonly property bool asks: OptionsFollow.state === "elsewhere" && !OptionsFollow.aside
    // It waits for somebody to look through what changes in the instances that are here.
    readonly property bool looks: taken && SettingsSync.fromOtherPc

    width: parent ? parent.width : 0
    height: words.height + 28
    visible: asks || taken

    Column {
        id: words
        x: 14
        y: 14
        width: parent.width - x - (buttons.visible ? buttons.width + 26 : 14)
        spacing: 2

        Label {
            width: parent.width
            text: offer.looks ? qsTr("Your settings wait for a look") : offer.taken ? qsTr("Your game settings follow you here") : qsTr("Use your game settings from your other PC?")
            role: "strong"
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Label {
            width: parent.width
            text: offer.looks ? qsTr("Settings, Sync shows what would change in your instances. Nothing changes before you say yes there.")
                : offer.taken ? qsTr("Keys, sound, language and chat are the same on both PCs from now on.")
                : OptionsFollow.changes > 0 ? qsTr("Your keys, sound, language and chat settings. They would change %1, and you look through it first. Graphics stay as they are.").arg(qsTr("%Ln settings here", "", OptionsFollow.changes))
                : qsTr("Your keys, sound, language and chat settings, for the instances on this PC. Graphics stay with each PC.")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
    }
    Row {
        id: buttons
        visible: !offer.taken
        anchors.right: parent.right
        anchors.rightMargin: 9
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6

        Button {
            objectName: "setupOptionsUse"
            size: "sm"
            text: qsTr("Use them here")
            onClicked: offer.taken = SettingsSync.enableFromAccount()
        }
        Button {
            objectName: "setupOptionsLater"
            size: "sm"
            variant: "ghost"
            text: qsTr("Not now")
            onClicked: OptionsFollow.putAside()
        }
    }
}

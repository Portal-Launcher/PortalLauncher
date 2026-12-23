import QtQuick
import Portal
import Portal.Backend
import "../friends/Social.js" as Social

// The packs you share, to invite somebody to one of them.
Menu {
    id: menu

    property string personId
    property string name
    readonly property var owned: Sharing.packs.filter(p => p.role === "owner")

    MenuItem {
        visible: menu.owned.length === 0
        height: visible ? implicitHeight : 0
        enabled: false
        text: qsTr("You are not sharing a pack yet")
    }
    // One item sits above the packs, hence the + 1.
    Instantiator {
        model: menu.owned

        delegate: MenuItem {
            required property var modelData
            readonly property bool joined: modelData.members.some(m => m.userId === menu.personId)
            readonly property bool asked: modelData.pending.some(m => m.userId === menu.personId)
            text: joined ? qsTr("%1, joined").arg(Social.clip(modelData.name, 34)) : asked ? qsTr("%1, invited").arg(Social.clip(modelData.name, 34)) : Social.clip(modelData.name, 34)
            iconName: joined ? "check" : "send"
            enabled: !joined && !asked
            onTriggered: {
                Sharing.invite(modelData, [menu.personId])
                App.toast("success", qsTr("Invited %1 to %2").arg(menu.name).arg(modelData.name), qsTr("It shows in their Portal, and waits there if they are away."))
            }
        }
        onObjectAdded: (index, object) => menu.insertItem(index + 1, object)
        onObjectRemoved: (index, object) => menu.removeItem(object)
    }
    MenuSeparator {}
    MenuItem {
        text: menu.owned.length === 0 ? qsTr("Share an instance") : qsTr("Share another instance")
        iconName: "plus"
        onTriggered: ShareFlow.share(null)
    }
}

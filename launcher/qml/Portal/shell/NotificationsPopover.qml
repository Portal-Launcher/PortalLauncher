import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// What is waiting for you: a new Portal, invites to a friend's pack, friend requests,
// and instances with a pack update. Each row says what it is and opens the place
// where it is answered; Portal's own update is answered right here.
Popover {
    id: pop

    // Instances with an update available
    property var updates: []

    signal openInstance(var instance)
    signal navigate(string page, var args)

    readonly property bool friendsOn: App.pages.indexOf("friends") >= 0 && Friends.signedIn
    // One list, the things somebody else is waiting on first.
    readonly property var notices: {
        const out = []
        // Invites to play together, from Portal: the Friends page has them in place.
        if (Together.signedIn) {
            for (const invite of Together.invites) {
                const pack = invite.kind === "pack"
                const sent = (invite.expires || 0) - (pack ? 7 * 24 * 3600 * 1000 : 30 * 60 * 1000)
                out.push({ kind: "together", key: "together-" + invite.id,
                           title: pack ? qsTr("%1 invites you to a pack").arg(invite.name) : qsTr("%1 invites you to their world").arg(invite.name),
                           detail: qsTr("Invited %1").arg(Format.ago(sent).toLowerCase()),
                           image: "", name: invite.name, icon: pack ? "package" : "door-open", target: null })
            }
        }
        if (friendsOn) {
            for (const invite of Friends.invites) {
                if (invite.state === "installing" || invite.state === "installed")
                    continue
                // Modrinth does not always say who sent it.
                const from = String(invite.from || "")
                out.push({ kind: "invite", key: "invite-" + invite.inviteId, title: invite.pack,
                           detail: from.length > 0 ? qsTr("%1 invited you, %2").arg(from).arg(Format.ago(invite.sentAt).toLowerCase())
                                                   : qsTr("Pack invite, %1").arg(Format.ago(invite.sentAt).toLowerCase()),
                           image: invite.fromAvatar || "", name: from, icon: "package", target: null })
            }
            for (const request of Friends.requests) {
                out.push({ kind: "request", key: "request-" + request.userId, title: request.name,
                           detail: qsTr("Wants to be friends, %1").arg(Format.ago(request.sentAt).toLowerCase()),
                           image: request.avatar || "", name: request.name, icon: "", target: null })
            }
        }
        // The same counts as the library and the instance's own pages, from the updates backend.
        const r = Updates.revision
        if (updates.length > 3) {
            // A long library would fill the list with the same line over and over, below what people sent.
            const names = updates.slice(0, 3).map(i => i.name).join(", ")
            out.push({ kind: "updates", key: "updates", title: Format.count(updates.length, qsTr("1 instance has updates"), qsTr("%1 instances have updates")),
                       detail: qsTr("%1 and %2 more").arg(names).arg(updates.length - 3), image: "", name: "", icon: "refresh-cw", target: null })
            return out
        }
        for (const instance of updates) {
            const s = Updates.stateFor(instance.instanceId)
            const mods = s.count || 0
            const pack = (s.packUpdate || "").length > 0
            const detail = pack && mods > 0 ? Format.count(mods, qsTr("%2 %3 is out, and 1 mod update"), qsTr("%2 %3 is out, and %1 mod updates")).arg(s.packName).arg(s.packUpdate)
                         : pack ? qsTr("%1 %2 is out").arg(s.packName).arg(s.packUpdate)
                         : Format.count(mods, qsTr("1 mod update waiting"), qsTr("%1 mod updates waiting"))
            out.push({ kind: "update", key: "update-" + instance.instanceId, title: instance.name,
                       detail: detail, image: instance.icon, name: "", icon: "", target: instance })
        }
        return out
    }
    readonly property int count: notices.length

    title: qsTr("Notifications")
    width: 372

    Column {
        width: parent.width

        // Only built while the popover is open, like the rows.
        Loader {
            id: portalNotice
            active: pop.visible
            width: parent.width
            visible: item !== null && item.shown
            sourceComponent: PortalUpdateNotice {}
        }
        Rectangle {
            visible: portalNotice.visible && list.visible
            x: 16
            width: parent.width - 32
            height: 1
            color: Theme.line
        }

        ListView {
            id: list
            visible: count > 0
            width: parent.width
            height: Math.min(contentHeight + topMargin + bottomMargin, 336)
            topMargin: 4
            bottomMargin: 4
            clip: true
            interactive: contentHeight + topMargin + bottomMargin > height
            // Only built while the popover is open.
            model: pop.visible ? pop.notices : []

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row

                required property var modelData

                function open() {
                    pop.close()
                    if (modelData.kind === "update")
                        pop.openInstance(modelData.target)
                    else if (modelData.kind === "updates")
                        pop.navigate("library", { onlyUpdates: true })
                    else
                        pop.navigate("friends", {})
                }

                width: list.width
                height: 56

                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("%1, %2").arg(modelData.title).arg(modelData.detail)

                HoverHandler {
                    id: hover
                }

                Rectangle {
                    x: 6
                    width: parent.width - 12
                    height: parent.height
                    radius: Theme.radius
                    color: hover.hovered ? Theme.hover : "transparent"
                }
                // An instance shows its icon; a person their face, or their initial.
                Loader {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32
                    height: 32
                    sourceComponent: row.modelData.kind === "update" ? instanceMark : row.modelData.name.length > 0 ? personMark : plainMark

                    Component {
                        id: instanceMark
                        Rectangle {
                            radius: 8
                            color: Theme.sunken

                            Image {
                                anchors.fill: parent
                                anchors.margins: 4
                                source: row.modelData.image
                                sourceSize: Qt.size(64, 64)
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }
                        }
                    }
                    Component {
                        id: plainMark
                        Rectangle {
                            radius: 8
                            color: Theme.accentWash

                            Icon {
                                anchors.centerIn: parent
                                name: row.modelData.icon
                                size: 16
                                color: Theme.accentText
                            }
                        }
                    }
                    Component {
                        id: personMark
                        Avatar {
                            name: row.modelData.name
                            image: row.modelData.image
                            size: 32
                        }
                    }
                }
                Column {
                    x: 60
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 84
                    spacing: 2

                    Label {
                        width: parent.width
                        text: row.modelData.title
                        role: "strong"
                    }
                    Label {
                        width: parent.width
                        text: row.modelData.detail
                        role: "small"
                        color: Theme.textMuted
                    }
                }
                Button {
                    objectName: "notificationOpen"
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    text: row.modelData.kind === "update" ? qsTr("Open") : row.modelData.kind === "updates" ? qsTr("Show") : qsTr("Answer")
                    Accessible.name: qsTr("%1: %2").arg(text).arg(row.modelData.title)
                    onClicked: row.open()
                }
            }
        }

        Item {
            visible: !list.visible && !portalNotice.visible
            width: parent.width
            height: 92

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 28
                text: qsTr("Nothing waiting")
                role: "strong"
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 50
                text: pop.friendsOn ? qsTr("Invites, friend requests and updates show up here.") : qsTr("New versions of Portal, mods and packs show up here.")
                role: "small"
                color: Theme.textDim
            }
        }
    }
}

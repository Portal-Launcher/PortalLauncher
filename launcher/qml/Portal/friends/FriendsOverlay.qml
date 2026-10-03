import QtQuick
import Portal
import Portal.Backend

// The friends and sharing surfaces that can appear over any page: the share
// dialog, the member update dialog, and the notices you can act on. The
// shell mounts one of these; pages reach it through ShareFlow.
Item {
    id: overlay

    signal navigate(string page, var args)

    Connections {
        target: ShareFlow
        function onShareRequested(instance, view) {
            if (!Friends.signedIn) {
                App.toast("info", qsTr("Sign in with Modrinth to share"), qsTr("Sharing uses your Modrinth account. Sign in on the Friends page."))
                overlay.navigate("friends", {})
                return
            }
            shareDialog.show(instance, view)
        }
        function onUpdateRequested(pack) {
            updateDialog.show(pack)
        }
    }

    Connections {
        target: Sharing
        function onMemberJoined(pack, name) {
            App.toast("success", qsTr("%1 joined %2").arg(name).arg(pack.name), "")
        }
    }

    ShareDialog {
        id: shareDialog
        onNavigate: (page, args) => overlay.navigate(page, args)
    }

    PackUpdateDialog {
        id: updateDialog
        onNavigate: (page, args) => overlay.navigate(page, args)
    }

    SocialToasts {
        id: notices
        anchors.right: parent.right
        anchors.rightMargin: 20
        y: 64
        quiet: ShareFlow.friendsVisible
        onOpenRequested: id => overlay.navigate("instance", { id: id })
    }

    Loader {
        id: preview
        anchors.fill: parent
    }

    // Hooks for scripted runs of the lab host. The launcher never calls this.
    function lab(c) {
        switch (c.cmd) {
        case "friends":
            if (c.what === "preview")
                preview.source = c.on ? App.labRoot + c.file : ""
            else
                Friends.lab(c)
            break
        case "sharing": Sharing.lab(c); break
        case "share": {
            const inst = c.id ? Library.byId(c.id) : c.index !== undefined ? Library.all[c.index] : null
            if (c.close)
                shareDialog.close()
            else
                ShareFlow.share(inst, c.view || "")
            break
        }
        case "packUpdate":
            if (c.close)
                updateDialog.close()
            else if (c.focusList)
                updateDialog.focusList()
            else
                ShareFlow.showUpdate(Sharing.byId(c.pack))
            break
        }
    }
}

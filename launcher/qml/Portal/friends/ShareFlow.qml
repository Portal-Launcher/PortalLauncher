pragma Singleton

import QtQuick

// Lets any page open the share surfaces without knowing where they live.
// The shell mounts one FriendsOverlay, which listens here.
QtObject {
    // instance may be null: the dialog then asks which instance to share.
    // view: "" picks the right one, or "invite", "members", "update".
    signal shareRequested(var instance, string view)
    // The member side: what an owner's update changes, before it is applied.
    signal updateRequested(var pack)

    // True while the Friends page is showing. Notices about friends are
    // held back then, because the page already shows what happened.
    property bool friendsVisible: false

    function share(instance, view) {
        shareRequested(instance || null, view || "")
    }

    function showUpdate(pack) {
        updateRequested(pack)
    }
}

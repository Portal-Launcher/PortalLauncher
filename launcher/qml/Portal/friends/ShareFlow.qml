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
    // A world friends keep going together: its sheet, one that is to become one ({ folder, name, size, and `people`, the
    // ids of friends who are picked from the start }), and what the
    // button on its card does.
    signal worldRequested(string id)
    signal newWorldRequested(string instanceId, var world)
    signal worldActed(string id, string key)
    // A shared pack that is looked after together, by its id. tab: changes, tests or people.
    signal crewRequested(string share, string tab)
    // Help from a friend with an instance.
    signal helpRequested(string instanceId)

    // True while the Friends page is showing. Notices about friends are
    // held back then, because the page already shows what happened.
    property bool friendsVisible: false

    // A username a friend link named; the Friends page offers it in its add form and clears it.
    property string pendingFriend: ""

    // Invites to play together that were put aside, by id: they no longer float over the pages and wait
    // under the bell and on the Friends page until they run out.
    property var setAside: []

    function putAside(id) {
        if (setAside.indexOf(id) < 0)
            setAside = setAside.concat([id])
    }

    function share(instance, view) {
        shareRequested(instance || null, view || "")
    }

    function showWorld(id) {
        worldRequested(id)
    }

    function keepGoing(instanceId, world) {
        newWorldRequested(instanceId, world)
    }

    function actOnWorld(id, key) {
        worldActed(id, key)
    }

    function askForHelp(instanceId) {
        helpRequested(instanceId)
    }

    function showCrew(share, tab) {
        crewRequested(share, tab || "changes")
    }

    function showUpdate(pack) {
        updateRequested(pack)
    }
}

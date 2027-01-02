import QtQuick
import Portal
import Portal.Backend
import "../people/PeopleWords.js" as PeopleWords
import "../instance/InstanceWords.js" as InstanceWords

// What the older parts of Portal have waiting, handed to the bell each time it changes: a new
// Portal, invites, friend requests and instances with updates. Newer parts tell the bell
// themselves (see NoticesBackend.h).
QtObject {
    id: sources

    // The instance whose page is open. That it is ready is no news once somebody has been there.
    property string viewed: ""
    property string before: ""
    onViewedChanged: {
        for (const id of [before, viewed]) {
            if (id.length > 0)
                Notices.done("ready." + id)
        }
        before = viewed
    }
    readonly property Connections played: Connections {
        target: Library
        function onRunningChanged() {
            for (const instance of Library.running)
                Notices.done("ready." + instance.instanceId)
        }
    }

    // Nothing starts until somebody signs in: no account yet, or a sign-in that ran out, as soon as Microsoft refuses it.
    readonly property var account: {
        const block = Library.playBlock
        if (Setup.needed || !block || !block.word)
            return []
        const again = block.fix === "signInAgain"
        return [{ key: "account", stamp: block.what + "/" + (block.accountId || ""), act: "fix", weight: again ? "now" : "soon", title: block.title, detail: block.detail,
                  icon: "log-in", button: block.fixLabel, action: "account.signIn" }]
    }
    onAccountChanged: Notices.publish("account", account)

    // Portal itself went down last time, until its report has been looked at.
    readonly property var crash: {
        const last = Diagnostics.lastCrash
        return !last || !last.id ? [] : [{ key: "crash:portal", stamp: String(last.id), act: "fix", weight: "soon", title: qsTr("Portal closed unexpectedly"), detail: last.cause || "",
                                            icon: "triangle-alert", at: last.when || 0, button: qsTr("See what happened"), action: "portal.report" }]
    }
    onCrashChanged: Notices.publish("crash", crash)

    readonly property bool friendsOn: App.pages.indexOf("friends") >= 0 && Friends.signedIn

    // Invites to play together, from Portal: their card comes up by itself, and the Friends page has them. A world is
    // joined right from the line; a pack installs something, so its line opens the invite itself.
    readonly property var together: !Together.signedIn ? [] : Together.invites.map(invite => {
        const pack = invite.kind === "pack"
        const sent = (invite.expires || 0) - (pack ? 7 * 24 * 3600 * 1000 : 30 * 60 * 1000)
        return { key: "together." + invite.id, act: "answer", weight: "now", ownCard: true,
                 detail: invite.game && invite.game.name ? invite.game.name : "",
                 title: pack ? qsTr("%1 invites you to a pack").arg(invite.name) : qsTr("%1 invites you to their world").arg(invite.name),
                 person: invite.name, icon: pack ? "package" : "door-open", at: sent > 0 ? sent : 0, until: invite.expires || 0,
                 button: pack ? qsTr("Take a look") : qsTr("Join"), action: pack ? "invite.look" : "together.accept", page: pack ? "" : "friends",
                 other: qsTr("Not now"), otherAction: "together.decline", otherSaid: qsTr("%1's invite is declined").arg(invite.name) }
    })
    readonly property var invites: !friendsOn ? [] : Friends.invites.filter(v => v.state !== "installing" && v.state !== "installed").map(invite => {
        // Modrinth does not always say who sent it.
        const from = String(invite.from || "")
        // Said yes to, and it did not arrive.
        if (invite.state === "failed")
            return { key: "invite." + invite.inviteId, stamp: "failed", act: "fix", weight: "now", title: qsTr("%1 could not be set up").arg(invite.pack),
                     detail: String(invite.error || "").length > 0 ? invite.error : qsTr("The install stopped before it finished."), icon: "package",
                     button: qsTr("Try again"), action: "friends.acceptInvite" }
        return { key: "invite." + invite.inviteId, act: "answer", weight: "now", ownCard: true,
                 title: invite.pack, detail: from.length > 0 ? qsTr("%1 invited you").arg(from) : qsTr("Pack invite"),
                 person: from, image: invite.fromAvatar || "", icon: "package", at: invite.sentAt || 0,
                 button: qsTr("Take a look"), action: "invite.look",
                 other: qsTr("Not now"), otherAction: "friends.declineInvite", otherSaid: qsTr("The invite to %1 is declined").arg(invite.pack) }
    })
    readonly property var requests: !friendsOn ? [] : Friends.requests.map(request => ({
        key: "request." + request.userId, act: "answer", weight: "now",
        title: request.name, detail: qsTr("Wants to be friends"), person: request.name, image: request.avatar || "",
        at: request.sentAt || 0, button: qsTr("Accept"), action: "friends.accept", page: "friends",
        other: qsTr("Not now"), otherAction: "friends.decline", otherSaid: qsTr("%1's request is declined").arg(request.name),
        fold: "requests", folded: qsTr("%1 people want to be friends"), foldedPage: "friends"
    }))
    // The same counts as the library and the instance's own pages, from the updates backend.
    readonly property var updates: {
        const r = Updates.revision
        return Library.updates.map(instance => {
            const s = Updates.stateFor(instance.instanceId)
            const mods = s.count || 0
            const pack = (s.packUpdate || "").length > 0
            const more = qsTr("%Ln mod updates", "", mods)
            // A new version of the pack is looked at on its own page: what changes, what is kept, and the way back.
            const project = pack ? InstanceWords.packProjectKey(instance.pack) : ""
            return { key: "updates." + instance.instanceId,
                     // One more mod in a pack of two hundred is not news again; a new version of the pack is.
                     stamp: pack ? String(s.packUpdate) : "mods",
                     act: "update", weight: pack ? "soon" : "quiet", title: instance.name, image: instance.icon,
                     detail: pack && mods > 0 ? qsTr("%1 %2 is out, and %3").arg(s.packName).arg(s.packUpdate).arg(more)
                           : pack ? qsTr("%1 %2 is out").arg(s.packName).arg(s.packUpdate) : more,
                     button: project.length > 0 ? qsTr("Update") : qsTr("Open"), page: project.length > 0 ? "discover" : "instance",
                     args: project.length > 0 ? { projectId: project, type: "modpack", projectTab: "versions", packInstanceId: instance.instanceId, update: true } : { id: instance.instanceId },
                     fold: "updates", folded: qsTr("%1 instances have updates"), foldedPage: "library", foldedArgs: { onlyUpdates: true } }
        })
    }
    // Its row with the progress and the restart is PortalUpdateNotice, so here it only counts.
    readonly property var portal: !PortalUpdate.waiting ? [] : [{ key: "portal", stamp: PortalUpdate.version + "/" + PortalUpdate.state,
        act: "update", weight: "soon", ownRow: true, title: qsTr("Portal %1").arg(PortalUpdate.version) }]

    // Before the first of a profile goes to friends, its owner is told and can choose.
    readonly property var profile: People.life === undefined || People.life.tell !== true || !(People.life.total >= 3600) ? [] : [{ key: "profile", act: "answer", weight: "soon",
        title: qsTr("Show your profile to your friends?"), detail: qsTr("Nobody can see it yet. Take a look, and choose who sees what."), icon: "user-round",
        button: qsTr("View"), page: "person", args: { id: "me" } }]
    onProfileChanged: Notices.publish("profile", profile)

    // A badge the service gave. It is told to its owner alone, and shows once they put it on.
    readonly property var badges: !People.available || !People.mine || !People.mine.badges ? [] : People.mine.badges.filter(b => b.isNew).map(b => ({
        key: "badge." + b.id, stamp: String(b.n || 1), act: "see", weight: "soon", title: qsTr("You have a new badge: %1").arg(PeopleWords.badge(b.id, b.n).name),
        detail: PeopleWords.badge(b.id, b.n).says, icon: "award", button: qsTr("View"), page: "badges" }))
    onBadgesChanged: Notices.publish("badges", badges)

    // Somebody commented on the player's profile.
    readonly property var guests: !People.available || !((People.mine || {}).newLines > 0) ? [] : [{ key: "guests", stamp: String(People.mine.newLines), act: "see", weight: "soon",
        title: People.mine.newLines === 1 ? qsTr("New comment on your profile") : qsTr("%1 new comments on your profile").arg(People.mine.newLines), icon: "notebook-pen",
        button: qsTr("Read"), page: "person", args: { id: "me", book: true } }]
    onGuestsChanged: Notices.publish("guests", guests)

    // Somebody answered what the player wrote on a friend's profile: one line for each profile.
    readonly property var answers: {
        const pages = {}
        for (const one of People.available ? (People.mine || {}).newAnswers || [] : [])
            (pages[one.page.id] = pages[one.page.id] || []).push(one)
        return Object.values(pages).map(all => ({ key: "answers." + all[0].page.id, stamp: String(all[0].id), act: "see", weight: "soon",
            title: all.length === 1 ? qsTr("%1 replied to your comment").arg(all[0].by.name) : qsTr("%Ln new replies to your comments", "", all.length),
            detail: all[0].by.id === all[0].page.id && all.length === 1 ? qsTr("On their profile.") : qsTr("On %1's profile.").arg(all[0].page.name), icon: "notebook-pen",
            button: qsTr("Read"), page: "person", args: { id: all[0].page.id, name: all[0].page.name, book: all[0].id } }))
    }
    onAnswersChanged: Notices.publish("answers", answers)

    // Comments and the lists of followers came later than the rest of the profile. They open for friends like everything
    // else, and stay shut for whoever keeps all they wrote, or their friends, to themselves.
    readonly property var late: People.available && People.mine && People.mine.state === "ready" && People.mine.saving !== true && People.life.tell !== true ? (People.mine.ask || []).concat(People.mine.askLists || []).filter(part => part !== "skins") : []
    property bool opened: false
    property bool openedLists: false
    onLateChanged: if (late.length > 0) Qt.callLater(openLate)
    function openLate() {
        if (late.length === 0)
            return
        const was = People.mine.who || {}
        const who = {}
        for (const part of late)
            who[part] = (part === "guests" ? was.words : was.friends) === "nobody" ? "nobody" : "friends"
        opened = who.guests === "friends"
        openedLists = who.followers === "friends"
        People.change({ who: who })
    }
    readonly property var news: !opened ? [] : [{ key: "profile-late", once: true, act: "see", weight: "soon", title: qsTr("Friends can now comment on your profile"),
        detail: qsTr("You can turn that off in Settings."), icon: "notebook-pen", button: qsTr("Settings"), page: "settings", args: { section: "portal", row: "profile" } }]
    onNewsChanged: Notices.publish("profile-late", news)
    readonly property var listNews: !openedLists ? [] : [{ key: "profile-lists", once: true, act: "see", weight: "soon", title: qsTr("Your profile now shows who your friends and followers are"),
        detail: qsTr("You can choose who sees each list in Settings."), icon: "users", button: qsTr("Settings"), page: "settings", args: { section: "portal", row: "profile" } }]
    onListNewsChanged: Notices.publish("profile-lists", listNews)

    // Up to 2.3.1 these had a setting. Said for a while to everybody who had a profile then, and gone once they took it off.
    readonly property var looks: !(People.available && People.mine && People.mine.state === "ready" && (People.mine.who || {}).skins === "everyone"
                                   && !(((People.mine.profile || {}).joined || 0) >= Date.UTC(2026, 11, 28))) ? [] : [{ key: "profile-looks", stamp: "1", once: true, act: "see", weight: "soon",
        title: qsTr("Everyone can now see your previous names, skins and capes"), detail: qsTr("You can hide any previous name or skin on your profile."), icon: "shirt",
        button: qsTr("Open"), page: "person", args: { id: "me", place: "wardrobe" }, until: Date.UTC(2027, 1, 1) }]
    onLooksChanged: Notices.publish("profile-looks", looks)

    // A skin put on here is on your profile a minute later, without waiting for tomorrow.
    readonly property Connections worn: Connections {
        target: Wardrobe
        function onWearSucceeded(skin) { People.skinChanged() }
    }

    onTogetherChanged: Notices.publish("together", together)
    onInvitesChanged: Notices.publish("invites", invites)
    onRequestsChanged: Notices.publish("requests", requests)
    onUpdatesChanged: Notices.publish("updates", updates)
    onPortalChanged: Notices.publish("portal", portal)
}

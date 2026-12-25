.pragma library

// What is said about a world friends keep going together. `w` is what SharedWorlds.world() returns.

function evenings(n) {
    return qsTr("%Ln saves", "", n)
}

// The day and time something can be done from.
function from(ms) {
    const at = new Date(ms)
    const time = Qt.formatTime(at, "HH:mm")
    return at.toDateString() === new Date().toDateString() ? qsTr("today at %1").arg(time) : qsTr("tomorrow at %1").arg(time)
}

function mayGoOn(w, now) {
    return w.without === true && now >= w.withoutFrom
}

// How it stands, in one line.
function state(w) {
    switch (w.state) {
    case "offered": return qsTr("%1 invited you to this world").arg(w.who)
    case "noDrive": return qsTr("Finish setup to host it")
    case "noPlace": return w.placeGone ? qsTr("Its instance is missing") : qsTr("Not in an instance yet")
    case "free": return qsTr("It's free")
    case "getting": return w.progress > 0 ? qsTr("Downloading, %1%").arg(Math.round(w.progress * 100)) : qsTr("Downloading")
    case "missing": return w.sealed ? qsTr("The latest save is in Google Drive") : w.who ? qsTr("The latest save is on %1's PC").arg(w.who) : qsTr("The latest save isn't here yet")
    case "played": return w.who ? qsTr("%1 is playing it").arg(w.who) : qsTr("Someone is playing it")
    case "left": return qsTr("%1's PC disconnected while playing").arg(w.who)
    case "otherPc": return qsTr("Open on your other PC")
    case "open": return qsTr("You're playing it")
    case "starting": return qsTr("Getting it ready")
    case "saving": return qsTr("Saving your world")
    case "waiting": return qsTr("Saved on this PC")
    case "question": return qsTr("Minecraft closed unexpectedly")
    case "closed": return qsTr("Nobody has it open")
    case "offline": return qsTr("Portal is offline")
    case "unclear": return w.gone ? qsTr("The folder with your latest save is missing") : qsTr("Something is wrong with its folder")
    case "over": return qsTr("No longer shared")
    }
    return ""
}

// "good", "busy", "warn" or "" for the colour of that line.
function tone(w) {
    if (w.state === "free")
        return "good"
    if (w.state === "played" || w.state === "open" || w.state === "offered" || w.state === "getting" || w.state === "noDrive")
        return "busy"
    if (w.state === "left" || w.state === "question" || w.state === "unclear" || w.state === "missing")
        return "warn"
    return ""
}

// The line under it: what went wrong, else what is going on, else who played last. `agoInside` is Format.agoInside.
function detail(w, now, agoInside) {
    if (w.problem)
        return w.problem
    if (w.givingTo)
        return w.givingLeft ? qsTr("Sending to %1, %2").arg(w.givingTo).arg(w.givingLeft) : qsTr("Sending to %1").arg(w.givingTo)
    if (w.shelf === "full")
        return qsTr("Your Google Drive is full, so friends can only host while your PC is on")
    if (w.shelf === "refused")
        return qsTr("Your Google account isn't allowed to share files, so friends can only host while your PC is on")
    if (w.shelf === "going" && w.state !== "played")
        return w.shelfLeft ? qsTr("Uploading to your Google Drive, %1").arg(w.shelfLeft) : qsTr("Uploading to your Google Drive")
    if (w.state === "unclear" && w.gone)
        return qsTr("It was deleted or moved. Your earlier saves are safe")
    if (w.state === "noDrive")
        return qsTr("With Google Drive you can play when everyone else is offline")
    if (w.state === "waiting")
        return qsTr("The others get it when Portal is back online")
    if (w.state === "closed")
        return qsTr("You can join when someone opens it")
    if (w.state === "played" && w.who && !w.whoIsFriend)
        return qsTr("You and %1 aren't friends on Portal yet").arg(w.who)
    if ((w.state === "missing" || w.state === "left") && w.without && now < w.withoutFrom)
        return qsTr("You can continue without it from %1").arg(from(w.withoutFrom))
    if (w.state === "missing" && w.sealed)
        return qsTr("You can open it once a friend who has the key is online with you")
    if (w.state === "missing" && w.unasked)
        return qsTr("You appear offline, so Portal can't get it from your friends")
    if (w.state === "missing" && !w.whoIsFriend)
        return qsTr("You and %1 aren't friends on Portal, so it can't come from their PC").arg(w.who)
    if (w.state === "missing")
        return qsTr("It downloads when you're both online")
    if (w.state === "offered" || w.state === "over")
        return ""
    if (w.onlyHere && w.people.length > 1 && w.people.some(p => !p.me && p.carries && p.agreed))
        return qsTr("The latest save is only on this PC")
    if (!w.lastAt)
        return qsTr("Nobody has played it yet")
    return w.lastMine ? qsTr("You played last, %1").arg(agoInside(w.lastAt)) : qsTr("%1 played last, %2").arg(w.lastBy).arg(agoInside(w.lastAt))
}

// The one thing to do next: { key, text, icon }, or null.
function action(w, now) {
    switch (w.state) {
    case "offered": return { key: "show", text: qsTr("Take a look"), icon: "arrow-right" }
    case "noDrive": return { key: "drive", text: qsTr("Connect Google Drive"), icon: "cloud" }
    case "noPlace": return { key: "play", text: qsTr("Choose an instance"), icon: "package" }
    case "free": return { key: "play", text: qsTr("Play"), icon: "play" }
    case "played": return !w.who ? (w.without ? { key: "without", text: qsTr("Continue without it"), icon: "play" } : null) : w.whoIsFriend ? { key: "join", text: qsTr("Join"), icon: "door-open" } : { key: "add", text: qsTr("Add %1").arg(w.who), icon: "user-plus" }
    case "missing":
    case "left": return mayGoOn(w, now) ? { key: "without", text: qsTr("Continue without it"), icon: "play" }
                      : w.state === "missing" && w.who && !w.whoIsFriend ? { key: "add", text: qsTr("Add %1").arg(w.who), icon: "user-plus" } : null
    case "offline": return w.alone ? { key: "alone", text: qsTr("Play anyway"), icon: "play" } : null
    case "question": return { key: "question", text: qsTr("Choose"), icon: "arrow-right" }
    case "unclear": return w.gone ? { key: "letGo", text: qsTr("Continue without it"), icon: "arrow-right" } : { key: "again", text: qsTr("Check again"), icon: "refresh-cw" }
    case "over": return { key: "over", text: qsTr("Choose"), icon: "arrow-right" }
    }
    return null
}

// What a person in it may do, and how far their copy is.
function person(p, number) {
    if (!p.agreed)
        return p.carries ? qsTr("Invited to host, no answer yet") : qsTr("Invited to join, no answer yet")
    if (p.out)
        return p.owner ? qsTr("Owner, has it open now") : qsTr("Has it open now")
    const role = p.owner ? qsTr("Owner") : p.carries ? qsTr("Can host") : qsTr("Can join")
    if (!p.carries || number === 0)
        return role
    const copy = p.has === 0 ? qsTr("has no copy yet") : p.has >= number ? qsTr("has the latest save") : qsTr("%1 behind").arg(evenings(number - p.has))
    return role + ", " + copy
}

// Which of their PCs could carry the world on right now.
function copies(w) {
    const all = w.people.filter(p => p.carries && p.agreed)
    const up = all.filter(p => p.has >= w.number).map(p => p.me ? qsTr("you") : p.name)
    const behind = all.filter(p => p.has < w.number)
    if (w.number === 0 || all.length < 2)
        return ""
    const has = up.length === all.length ? qsTr("Everyone who can host has the latest save") : up.length > 0 ? qsTr("Has the latest save: %1").arg(up.join(", ")) : ""
    if (w.shelved)
        return qsTr("The latest save is in Google Drive, so no one's PC has to be on")
    return behind.length === 0 || up.length === 0 ? has : has + ". " + qsTr("Still waiting for it: %1").arg(behind.map(p => p.me ? qsTr("you") : p.name).join(", "))
}

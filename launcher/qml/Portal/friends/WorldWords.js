.pragma library

// What is said about a world friends keep going together. `w` is what SharedWorlds.world() returns.

function evenings(n) {
    return qsTr("%Ln evenings", "", n)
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
    case "offered": return qsTr("%1 wants to keep it going with you").arg(w.who)
    case "noDrive": return qsTr("One step is missing to carry it on")
    case "noPlace": return w.placeGone ? qsTr("Its instance isn't here any more") : qsTr("Not in any instance here yet")
    case "free": return qsTr("It's free")
    case "getting": return w.progress > 0 ? qsTr("On its way to you, %1%").arg(Math.round(w.progress * 100)) : qsTr("On its way to you")
    case "missing": return w.sealed ? qsTr("The newest evening is in Google Drive") : w.who ? qsTr("The newest evening is on %1's PC").arg(w.who) : qsTr("The newest evening isn't here yet")
    case "played": return w.who ? qsTr("%1 is playing it").arg(w.who) : qsTr("Somebody is playing it")
    case "left": return qsTr("%1's PC went away in the middle").arg(w.who)
    case "otherPc": return qsTr("Open on your other PC")
    case "open": return qsTr("You're in it")
    case "starting": return qsTr("Getting it ready")
    case "saving": return qsTr("Putting your evening away")
    case "waiting": return qsTr("Your evening is safe on this PC")
    case "question": return qsTr("Minecraft stopped in the middle")
    case "closed": return qsTr("Nobody has it open")
    case "offline": return qsTr("Portal is offline")
    case "unclear": return w.gone ? qsTr("The folder of your evening is gone") : qsTr("Something is wrong with its folder")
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
        return w.givingLeft ? qsTr("On its way to %1, %2").arg(w.givingTo).arg(w.givingLeft) : qsTr("On its way to %1").arg(w.givingTo)
    if (w.shelf === "full")
        return qsTr("Your Google Drive is full, so friends can play on only while your PC is on")
    if (w.shelf === "refused")
        return qsTr("Your Google account may not share files, so friends can play on only while your PC is on")
    if (w.shelf === "going" && w.state !== "played")
        return w.shelfLeft ? qsTr("On its way to your Google Drive, %1").arg(w.shelfLeft) : qsTr("On its way to your Google Drive")
    if (w.state === "unclear" && w.gone)
        return qsTr("It was deleted or moved. Everything up to the evening before is safe")
    if (w.state === "noDrive")
        return qsTr("With Google Drive you can play it while everybody else is away")
    if (w.state === "waiting")
        return qsTr("The others get it when Portal is back online")
    if (w.state === "closed")
        return qsTr("Come in as soon as somebody opens it")
    if (w.state === "played" && w.who && !w.whoIsFriend)
        return qsTr("You and %1 aren't friends on Portal yet").arg(w.who)
    if ((w.state === "missing" || w.state === "left") && w.without && now < w.withoutFrom)
        return qsTr("You can go on without it from %1").arg(from(w.withoutFrom))
    if (w.state === "missing" && w.untold)
        return qsTr("It comes once you say yes to connecting your PCs")
    if (w.state === "missing" && w.sealed)
        return qsTr("Your PC gets the key once a friend who has it is online with you")
    if (w.state === "missing" && w.unasked)
        return qsTr("You appear offline, so nobody's PC was asked for it")
    if (w.state === "missing" && !w.whoIsFriend)
        return qsTr("You and %1 aren't friends on Portal, so it can't come from their PC").arg(w.who)
    if (w.state === "missing")
        return qsTr("It comes by itself once you're both online")
    if (w.state === "offered" || w.state === "over")
        return ""
    if (w.onlyHere && w.untold)
        return qsTr("Your friends get the last evening once you say yes to connecting your PCs")
    if (w.onlyHere && w.people.length > 1 && w.people.some(p => !p.me && p.carries && p.agreed))
        return qsTr("The last evening is only on this PC so far")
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
    case "played": return !w.who ? (w.without ? { key: "without", text: qsTr("Go on without it"), icon: "play" } : null) : w.whoIsFriend ? { key: "join", text: qsTr("Join"), icon: "door-open" } : { key: "add", text: qsTr("Add %1").arg(w.who), icon: "user-plus" }
    case "missing":
        if (w.untold)
            return { key: "direct", text: qsTr("Take a look"), icon: "arrow-right" }
        // fallthrough
    case "left": return mayGoOn(w, now) ? { key: "without", text: qsTr("Go on without it"), icon: "play" }
                      : w.state === "missing" && w.who && !w.whoIsFriend ? { key: "add", text: qsTr("Add %1").arg(w.who), icon: "user-plus" } : null
    case "offline": return w.alone ? { key: "alone", text: qsTr("Play anyway"), icon: "play" } : null
    case "question": return { key: "question", text: qsTr("Decide"), icon: "arrow-right" }
    case "unclear": return w.gone ? { key: "letGo", text: qsTr("Go on without it"), icon: "arrow-right" } : { key: "again", text: qsTr("Look again"), icon: "refresh-cw" }
    case "over": return { key: "over", text: qsTr("Decide"), icon: "arrow-right" }
    }
    return null
}

// What a person in it may do, and how far their copy is.
function person(p, number) {
    if (!p.agreed)
        return p.carries ? qsTr("Asked to carry it on, no answer yet") : qsTr("Asked to come in, no answer yet")
    if (p.out)
        return p.owner ? qsTr("Owner, has it open now") : qsTr("Has it open now")
    const role = p.owner ? qsTr("Owner") : p.carries ? qsTr("May carry it on") : qsTr("May come in")
    if (!p.carries || number === 0)
        return role
    const copy = p.has === 0 ? qsTr("has no copy yet") : p.has >= number ? qsTr("has the newest evening") : qsTr("%1 behind").arg(evenings(number - p.has))
    return role + ", " + copy
}

// Which of their PCs could carry the world on right now.
function copies(w) {
    const all = w.people.filter(p => p.carries && p.agreed)
    const up = all.filter(p => p.has >= w.number).map(p => p.me ? qsTr("you") : p.name)
    const behind = all.filter(p => p.has < w.number)
    if (w.number === 0 || all.length < 2)
        return ""
    const has = up.length === all.length ? qsTr("Everybody who may carry it on has the newest evening") : up.length > 0 ? qsTr("The newest evening is with %1").arg(up.join(", ")) : ""
    if (w.shelved)
        return qsTr("The newest evening is in Google Drive, so nobody's PC has to be on")
    return behind.length === 0 || up.length === 0 ? has : has + ". " + qsTr("Still on its way to: %1").arg(behind.map(p => p.me ? qsTr("you") : p.name).join(", "))
}

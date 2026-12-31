.pragma library

// What the service's short names for answers and words are called here. A word this launcher does not know (a newer
// one wrote it) is left out.

function answer(value) {
    return value > 1 ? { label: qsTr("Recommended"), icon: "thumbs-up" }
         : { label: qsTr("Not recommended"), icon: "thumbs-down" }
}

// The same as something to press.
function choice(value) {
    return value > 1 ? { label: qsTr("Recommend"), icon: "thumbs-up" }
         : { label: qsTr("Don't recommend"), icon: "thumbs-down" }
}

// What friends say about a project, in a few words: a friend's name says more than a number.
function friends(said) {
    const yes = (said && said.yes) || []
    const no = (said && said.no) || []
    if (yes.length === 1)
        return qsTr("%1 recommends it").arg(yes[0].name)
    if (yes.length === 2)
        return qsTr("%1 and %2 recommend it").arg(yes[0].name).arg(yes[1].name)
    if (yes.length > 2)
        return qsTr("%1 and %2 other friends recommend it").arg(yes[0].name).arg(yes.length - 1)
    if (no.length === 1)
        return qsTr("%1 doesn't recommend it").arg(no[0].name)
    return no.length > 1 ? qsTr("%1 friends don't recommend it").arg(no.length) : ""
}

// Who is in it right now: Friends.inPack().
function playing(there) {
    if (there.length === 0)
        return ""
    if (there.length === 1)
        return qsTr("%1 is playing it now").arg(there[0].name)
    if (there.length === 2)
        return qsTr("%1 and %2 are playing it now").arg(there[0].name).arg(there[1].name)
    return qsTr("%1 and %2 other friends are playing it now").arg(there[0].name).arg(there.length - 1)
}

function tag(key) {
    switch (key) {
    case "exploration": return qsTr("Exploration")
    case "quests": return qsTr("Quests")
    case "story": return qsTr("Story")
    case "tech": return qsTr("Tech")
    case "magic": return qsTr("Magic")
    case "building": return qsTr("Building")
    case "combat": return qsTr("Combat")
    case "farming": return qsTr("Farming")
    case "hard": return qsTr("Hard")
    case "relaxed": return qsTr("Relaxed")
    case "long-lasting": return qsTr("Lasts for months")
    case "good-together": return qsTr("Good with friends")
    case "good-alone": return qsTr("Good alone")
    case "beautiful": return qsTr("Beautiful")
    case "sounds": return qsTr("Great sounds")
    case "atmosphere": return qsTr("Atmosphere")
    case "faithful": return qsTr("Close to vanilla")
    case "natural": return qsTr("Natural light")
    case "dramatic": return qsTr("Dramatic")
    case "runs-well": return qsTr("Runs well")
    case "heavy": return qsTr("Needs a strong PC")
    case "easy-start": return qsTr("Easy to start")
    case "needs-time": return qsTr("Takes time to learn")
    case "many-options": return qsTr("Lots of settings")
    case "essential": return qsTr("Can't play without it")
    case "unfinished": return qsTr("Feels unfinished")
    case "buggy": return qsTr("Crashes or bugs")
    }
    return ""
}

// What can be said of each kind of project, in the order it is offered.
function tagsFor(type) {
    switch (type) {
    case "modpack": return ["exploration", "quests", "story", "tech", "magic", "building", "combat", "hard", "relaxed", "long-lasting", "good-together", "good-alone", "runs-well", "heavy", "buggy"]
    case "mod": return ["essential", "exploration", "building", "combat", "farming", "tech", "magic", "beautiful", "easy-start", "needs-time", "many-options", "runs-well", "heavy", "unfinished", "buggy"]
    case "shader": return ["beautiful", "natural", "dramatic", "atmosphere", "faithful", "many-options", "runs-well", "heavy", "buggy"]
    case "resourcepack": return ["beautiful", "faithful", "atmosphere", "building", "sounds", "runs-well", "heavy", "unfinished", "buggy"]
    }
    return ["exploration", "building", "combat", "hard", "relaxed", "faithful", "good-together", "easy-start", "runs-well", "unfinished", "buggy"]
}

function audience(key) {
    return key === "everyone" ? { label: qsTr("Everyone"), icon: "globe", detail: qsTr("Anybody on Portal can read it, with your Minecraft name.") }
         : key === "nobody" ? { label: qsTr("Only me"), icon: "lock", detail: qsTr("Only you can read it. Your answer still counts in the total, without your name.") }
         : { label: qsTr("Friends"), icon: "users", detail: qsTr("Your friends on Portal can read it. It counts in the total, without your name.") }
}

function whys() {
    return [
        { key: "rude", label: qsTr("Rude or hateful") },
        { key: "person", label: qsTr("About a person, not the project") },
        { key: "spam", label: qsTr("Advertising or nonsense") },
        { key: "untrue", label: qsTr("Written by someone who hasn't played it") },
        { key: "other", label: qsTr("Something else") }
    ]
}

// "42 h played", or for what sits inside an instance, how long that was played.
function time(minutes, type) {
    if (minutes === undefined)
        return qsTr("Played enough to rate it")
    const h = Math.floor(minutes / 60)
    const said = h < 1 ? qsTr("under an hour") : h === 1 ? qsTr("1 hour") : qsTr("%1 hours").arg(h.toLocaleString(Qt.locale(), "f", 0))
    return type === "modpack" ? qsTr("Played %1").arg(said) : qsTr("%1 in packs that have it").arg(h < 1 ? qsTr("Under an hour") : said)
}

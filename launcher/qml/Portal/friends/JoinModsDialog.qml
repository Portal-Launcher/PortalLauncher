import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "Social.js" as Social

// On the way into a friend's world that runs mods you do not have: which ones, where they come from and how much
// it is, and one press that gets them into an instance of their own. Nothing is fetched before that press.
// It opens and closes with JoinMods; closing it by hand is turning back.
Dialog {
    id: dialog

    // The friend's pack is being fetched whole; whoever hears this asks again once it is there.
    signal packRequested(var wait)

    readonly property string phase: JoinMods.phase
    // A pack from Modrinth or CurseForge has more than its mods: its settings and quests come with the whole of it.
    readonly property bool wholePack: shownPhase === "offer" && !carried && JoinMods.targetNew && String((Together.visit.game || {}).pack || "").length > 0
    // These stay with the words while the window fades out.
    property string friendName: ""
    property string worldName: ""
    // A world friends keep going together goes by its own name, and is opened here instead of joined.
    readonly property bool carried: worldName.length > 0
    // Who can say where a mod comes from.
    readonly property string asked: friendName.length > 0 ? friendName : qsTr("your friends")
    readonly property string place: carried ? worldName : qsTr("%1's world").arg(friendName)
    readonly property var rows: phase === "byHand" ? JoinMods.manual : JoinMods.rows
    // How many files are still to be fetched by hand; it counts down as Portal finds them.
    readonly property int toFetch: phase === "byHand" ? Math.max(1, rows.filter(one => one.state !== "found").length) : 1
    readonly property int coming: JoinMods.fetchable + JoinMods.byHand
    // Nothing has to be fetched or asked for: an instance is missing, or it needs the world's build of the loader.
    readonly property bool onlyInstance: coming === 0 && JoinMods.notListed === 0 && JoinMods.unknown === 0
    readonly property bool loaderMoves: JoinMods.loaderNow.length > 0
    readonly property string loaderWords: loaderMoves ? " " + qsTr("%1 becomes %2 there.").arg(JoinMods.loaderNow).arg(JoinMods.loaderThen) : ""
    // About the pack as a whole, before any of its mods: another version of it, or files somebody changed by hand.
    readonly property bool aboutPack: shownPhase === "version" || shownPhase === "update" || shownPhase === "rules"
    readonly property bool bothNamed: JoinMods.theirVersion.length > 0 && JoinMods.myVersion.length > 0 && JoinMods.theirVersion !== JoinMods.myVersion
    readonly property bool canGoAsIs: JoinMods.chosen.length > 0 && (shownPhase === "offer" || shownPhase === "failed" || shownPhase === "asking" || shownPhase === "version" || shownPhase === "rules")
    readonly property bool listed: (phase === "offer" || phase === "byHand") && rows.length > 0
    // The words stay up while the window fades out, when there is nothing behind it any more.
    property string shownPhase: ""
    onPhaseChanged: follow()
    Component.onCompleted: follow()

    function follow() {
        if (phase.length > 0) {
            friendName = JoinMods.friendName
            worldName = JoinMods.worldName
            shownPhase = phase
            if (!opened)
                open()
        } else if (visible) {
            close()
        }
    }
    // Escape and a press beside it. Everything else ends by the phase, which is empty by then.
    onClosed: if (JoinMods.phase.length > 0) JoinMods.turnBack()

    function modCount(n) {
        return qsTr("%Ln mods", "", n)
    }

    function whereWords(row) {
        switch (row.where) {
        case "modrinth": return qsTr("Modrinth")
        case "curseforge": return qsTr("CurseForge")
        case "page": return qsTr("Download on CurseForge's page")
        case "unknown": return qsTr("Could not be checked")
        default: return qsTr("Not listed anywhere")
        }
    }

    objectName: "joinModsDialog"
    // A press beside it would stop what is on its way.
    closePolicy: shownPhase === "getting" || shownPhase === "byHand" ? T.Popup.CloseOnEscape : T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    width: Math.min(560, parent ? parent.width - 48 : 560)
    title: shownPhase === "asking" ? qsTr("Looking at what %1 runs").arg(place)
         : shownPhase === "getting" ? qsTr("Getting ready for %1").arg(place)
         : shownPhase === "byHand" ? qsTr("%Ln mods have to be downloaded by you", "", toFetch)
         : shownPhase === "failed" ? qsTr("The mods are not all here yet")
         : shownPhase === "version" ? (bothNamed ? qsTr("%1 plays version %2 of this pack, you have %3").arg(friendName).arg(JoinMods.theirVersion).arg(JoinMods.myVersion)
                                                 : qsTr("%1 plays another version of this pack").arg(friendName))
         : shownPhase === "update" ? qsTr("%1 has a newer version of your pack").arg(friendName)
         : shownPhase === "rules" ? qsTr("%1 changed something in this pack").arg(place)
         : coming > 0 ? qsTr("%1 runs mods you don't have").arg(place)
         : JoinMods.unknown > 0 ? qsTr("The mod sites could not be asked")
         : JoinMods.notListed === 1 ? qsTr("Portal can't get a mod of %1").arg(place)
         : JoinMods.notListed > 0 ? qsTr("Portal can't get the mods of %1").arg(place)
         : !JoinMods.targetNew ? qsTr("%1 has changed").arg(place)
         : qsTr("%1 needs another instance").arg(place)
    subtitle: shownPhase === "asking" ? qsTr("It runs %1. Portal is asking Modrinth and CurseForge for the mods you don't have.").arg(JoinMods.game)
            : shownPhase === "getting" ? qsTr("The game starts by itself when everything is here. Your own instances stay as they are.")
            : shownPhase === "byHand" && toFetch === 1 ? qsTr("Its author only allows downloads from CurseForge itself. Open its page and download the file; Portal finds it in your Downloads folder and goes on by itself.")
            : shownPhase === "byHand" ? qsTr("Their authors only allow downloads from CurseForge itself. Open each page and download the file; Portal finds it in your Downloads folder and goes on by itself.")
            : shownPhase === "failed" ? JoinMods.problem
            : shownPhase === "version" ? qsTr("Portal can get you the same version as an instance of its own. The one you have stays as it is.")
            : shownPhase === "update" ? (JoinMods.problem.length > 0 ? JoinMods.problem : qsTr("You left its last update out. Take it now, and Portal goes on to %1 by itself.").arg(place))
            : shownPhase === "rules" ? qsTr("The mods are the same, but some recipes or quests may be different from yours. You can still get in.")
            : coming > 0 ? (JoinMods.targetNew ? qsTr("It runs %1. Portal can put the same mods into an instance of its own, \"%2\". Your other instances stay as they are.").arg(JoinMods.game).arg(JoinMods.target)
                                               : qsTr("It runs %1, and something changed since you last played there. Portal brings \"%2\" up to date.").arg(JoinMods.game).arg(JoinMods.target) + loaderWords + " " + qsTr("Your other instances stay as they are."))
            : JoinMods.unknown > 0 ? qsTr("Modrinth or CurseForge did not answer, so Portal can't say where these mods come from.")
            : JoinMods.notListed === 1 ? qsTr("Neither Modrinth nor CurseForge lists the mod it needs. Ask %1 where it comes from.").arg(asked)
            : JoinMods.notListed > 0 ? qsTr("Neither Modrinth nor CurseForge lists them. Ask %1 where they come from.").arg(asked)
            : !JoinMods.targetNew ? qsTr("Something changed since you last played there. Portal brings \"%1\" up to date.").arg(JoinMods.target) + loaderWords
            : qsTr("It runs %1. Portal makes an instance for it, \"%2\", and takes you there.").arg(JoinMods.game).arg(JoinMods.target)

    Column {
        width: parent ? parent.width : 0
        spacing: 12

        // Asking and getting: how far it is.
        Column {
            visible: dialog.shownPhase === "asking" || dialog.shownPhase === "getting"
            width: parent.width
            spacing: 10

            ProgressBar {
                objectName: "joinModsBar"
                width: parent.width
                height: 6
                value: dialog.shownPhase === "getting" ? JoinMods.progress : 0
                indeterminate: visible && value <= 0
            }
            Item {
                visible: dialog.shownPhase === "getting"
                width: parent.width
                height: stageWords.height

                Label {
                    id: stageWords
                    width: parent.width - 60
                    text: JoinMods.stage
                    role: "small"
                    color: Theme.textMuted
                }
                Label {
                    anchors.right: parent.right
                    text: JoinMods.progress > 0 ? Math.round(JoinMods.progress * 100) + "%" : ""
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
            }
        }

        // What cannot come along, before the list: it decides whether going there makes sense.
        Rectangle {
            visible: dialog.shownPhase === "offer" && dialog.coming > 0 && (JoinMods.notListed > 0 || JoinMods.unknown > 0)
            width: parent.width
            height: visible ? warnWords.height + 24 : 0
            radius: Theme.radius
            color: Theme.raised

            Icon {
                x: 12
                y: 12
                size: 18
                name: "alert-triangle"
                color: Theme.warning
            }
            Label {
                id: warnWords
                x: 42
                y: 12
                width: parent.width - 54
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
                text: JoinMods.notListed > 0
                      ? qsTr("%Ln of them are on neither Modrinth nor CurseForge, and Portal doesn't fetch what they don't list. You may not get in without them. Ask %1 for them.", "", JoinMods.notListed).arg(dialog.asked)
                      : qsTr("%Ln of them could not be looked up, because a mod site did not answer.", "", JoinMods.unknown)
            }
        }

        // The way in that is always there, with what it means.
        Label {
            visible: dialog.canGoAsIs && dialog.shownPhase !== "asking" && !dialog.onlyInstance && !dialog.aboutPack
            width: parent.width
            text: dialog.carried ? qsTr("Playing without them in \"%1\" changes the world for everybody: what those mods added to it is gone.").arg(JoinMods.chosen)
                                 : qsTr("Joining without them uses \"%1\" as it is, and the world may turn you away.").arg(JoinMods.chosen)
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }

        ListView {
            id: list
            objectName: "joinModsList"
            visible: dialog.listed
            width: parent.width
            // Whole rows, and half of one more as a sign that there are more.
            readonly property int fits: Math.max(3, Math.floor(((dialog.parent ? dialog.parent.height : 720) - 440) / 52))
            height: visible ? (count <= fits ? count * 52 : fits * 52 + 26) : 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: dialog.listed ? dialog.rows : []
            activeFocusOnTab: contentHeight > height
            keyNavigationEnabled: false
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Mods of %1").arg(dialog.place)

            Keys.onDownPressed: contentY = Math.min(contentY + 52, Math.max(0, contentHeight - height))
            Keys.onUpPressed: contentY = Math.max(0, contentY - 52)

            SmoothWheel {
                flickable: list
            }
            ScrollBar.vertical: ScrollBar {
                persistent: true
            }
            FocusRing {
                visible: list.activeFocus
                ringRadius: Theme.radius
            }

            delegate: Item {
                id: row
                required property var modelData
                readonly property bool manual: dialog.phase === "byHand"
                readonly property string label: manual ? modelData.title : modelData.name
                readonly property bool found: manual && modelData.state === "found"
                // Left out by the switch below.
                readonly property bool skipped: !manual && modelData.left === true
                readonly property bool stuck: !manual && (modelData.where === "notListed" || modelData.where === "unknown")

                width: list.width - (list.contentHeight > list.height ? 14 : 0)
                height: 52
                opacity: skipped ? 0.4 : 1
                Behavior on opacity {
                    enabled: !Theme.reduceMotion
                    NumberAnimation { duration: 140 }
                }
                Accessible.role: Accessible.ListItem
                Accessible.name: label + ", " + under.text

                PixelGlyph {
                    y: 8
                    width: 36
                    height: 36
                    cornerRadius: 8
                    name: row.label
                }
                Label {
                    x: 50
                    y: 6
                    width: parent.width - 50 - end.width - 10
                    text: row.label
                    role: "strong"
                }
                Label {
                    id: under
                    x: 50
                    y: 27
                    width: parent.width - 50 - end.width - 10
                    role: "small"
                    color: row.stuck ? Theme.warning : Theme.textMuted
                    text: row.manual ? (row.found ? qsTr("Found in your Downloads folder") : row.modelData.name)
                                     : [dialog.whereWords(row.modelData),
                                        row.modelData.have.length > 0 ? qsTr("you have %1, the world %2").arg(row.modelData.have).arg(row.modelData.version || qsTr("another build")) : row.modelData.version,
                                        row.skipped ? qsTr("left out") : row.modelData.looks ? qsTr("optional") : ""].filter(t => t.length > 0).join(", ")
                }
                Row {
                    id: end
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Label {
                        visible: !row.manual && !row.stuck
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.manual ? "" : Social.bytes(row.modelData.size)
                        role: "small"
                        tabular: true
                        color: Theme.textMuted
                    }
                    Icon {
                        visible: row.found
                        anchors.verticalCenter: parent.verticalCenter
                        size: 18
                        name: "check"
                        color: Theme.positive
                    }
                    Button {
                        objectName: row.manual ? "joinModsPage-" + row.modelData.id : ""
                        visible: row.manual && !row.found
                        size: "sm"
                        iconName: "external-link"
                        text: qsTr("Open page")
                        Accessible.name: qsTr("Open the page of %1").arg(row.label)
                        onClicked: JoinMods.openPage(row.modelData.url)
                    }
                }
            }
        }

        Item {
            visible: dialog.shownPhase === "offer" && JoinMods.looks > 0
            width: parent.width
            height: visible ? Math.max(looksWords.height, 24) : 0

            Column {
                id: looksWords
                width: parent.width - 58
                spacing: 2

                Label {
                    width: parent.width
                    text: qsTr("Also the %Ln optional mods", "", JoinMods.looks)
                    role: "strong"
                }
                Label {
                    width: parent.width
                    text: dialog.carried ? qsTr("They only change your own game, such as performance, maps and lighting. The world is the same without them.")
                                         : qsTr("They only change your own game, such as performance, maps and lighting. You get in without them.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }
            Switch {
                objectName: "joinModsLooks"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                checked: JoinMods.withLooks
                Accessible.name: qsTr("Also get the optional mods")
                onToggled: JoinMods.withLooks = checked
            }
        }
    }

    actions: [
        Button {
            objectName: "joinModsBack"
            text: dialog.shownPhase === "getting" || dialog.shownPhase === "byHand" ? qsTr("Stop") : qsTr("Not now")
            onClicked: JoinMods.turnBack()
        },
        Button {
            objectName: "joinModsAsIs"
            visible: dialog.canGoAsIs
            variant: dialog.shownPhase === "rules" ? "primary" : "secondary"
            text: dialog.aboutPack ? qsTr("Join as it is") : dialog.carried ? (dialog.onlyInstance ? qsTr("Play as it is") : qsTr("Play without them")) : dialog.onlyInstance ? qsTr("Join as it is") : qsTr("Join without them")
            tip: qsTr("With \"%1\" as it is now").arg(JoinMods.chosen)
            onClicked: JoinMods.goAnyway()
        },
        Button {
            objectName: "joinModsPack"
            visible: dialog.wholePack
            iconName: "package"
            text: qsTr("Get the whole pack")
            tip: qsTr("%1 plays a published pack. This opens the same version of it, with its settings and not only its mods.").arg(dialog.friendName)
            onClicked: {
                const wait = { userId: Together.visit.host, friendName: dialog.friendName, game: Together.visit.game, inviteId: "", pack: true }
                if (!Together.openPack(wait.game))
                    return
                JoinMods.turnBack()
                dialog.packRequested(wait)
            }
        },
        Button {
            objectName: "joinModsVersion"
            visible: dialog.shownPhase === "version"
            variant: "primary"
            iconName: "download"
            text: JoinMods.theirVersion.length > 0 ? qsTr("Get %1 for %2").arg(JoinMods.theirVersion).arg(dialog.place) : qsTr("Get it for %1").arg(dialog.place)
            tip: qsTr("Opens this version of the pack. Portal asks about %1 again once it is installed.").arg(dialog.place)
            onClicked: {
                const wait = { userId: Together.visit.host, friendName: dialog.friendName, game: Together.visit.game, inviteId: "", pack: true, exact: true }
                if (!Together.openPack({ pack: JoinMods.packWanted }))
                    return
                JoinMods.turnBack()
                dialog.packRequested(wait)
            }
        },
        Button {
            objectName: "joinModsUpdate"
            visible: dialog.shownPhase === "update"
            variant: "primary"
            iconName: "download"
            text: qsTr("Update and join")
            onClicked: JoinMods.get()
        },
        Button {
            objectName: "joinModsAgain"
            visible: dialog.shownPhase === "failed" || (dialog.shownPhase === "offer" && JoinMods.unknown > 0)
            variant: dialog.shownPhase === "failed" || dialog.coming === 0 ? "primary" : "secondary"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: JoinMods.again()
        },
        Button {
            objectName: "joinModsGet"
            visible: dialog.shownPhase === "offer" && (dialog.coming > 0 || dialog.onlyInstance)
            variant: "primary"
            iconName: JoinMods.fetchable === 0 && dialog.coming > 0 ? "arrow-right" : "download"
            // Nothing comes by itself: the press only leads to the pages, and says so.
            text: dialog.coming === 0 ? (JoinMods.targetNew ? (dialog.carried ? qsTr("Make it and play") : qsTr("Make it and join")) : dialog.carried ? qsTr("Update it and play") : qsTr("Update it and join")) : JoinMods.fetchable === 0 ? (dialog.coming === 1 ? qsTr("Show the download page") : qsTr("Show the download pages"))
                                                             : qsTr("Get %1, %2").arg(dialog.modCount(dialog.coming)).arg(Social.bytes(JoinMods.bytes))
            onClicked: JoinMods.get()
        }
    ]
}

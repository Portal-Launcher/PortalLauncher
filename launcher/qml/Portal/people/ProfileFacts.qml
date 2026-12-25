import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords
import "PeopleLinks.js" as PeopleLinks

// The few facts under the picture of a profile: how many people, where, since when, what they like to do, and where else
// they are to be found. Only what there is; nothing here is ever an empty place.
Column {
    id: facts

    property var profile: ({})
    property real friendsSince: 0      // the two of you
    property var lists: []             // which of the counts open a list of people

    signal listRequested(string list)
    signal copyRequested(string text)

    // Everything in the first row stands on one line.
    readonly property int lineY: 21
    readonly property var counts: profile.counts || ({})
    readonly property var links: PeopleLinks.shown(profile.links)
    readonly property bool any: people.count > 0 || things.count > 0 || links.length > 0

    visible: any
    spacing: 12

    Flow {
        id: line
        // Far apart beside each other, close when they wrap: the room between two stands inside each one.
        readonly property int apart: 24
        width: parent.width + apart
        spacing: 2
        visible: people.count > 0 || things.count > 0

        Repeater {
            id: people
            model: {
                const out = []
                const c = facts.counts
                if (c.friends !== undefined)
                    out.push({ key: "friends", n: c.friends, about: c.friends === 1 ? qsTr("friend") : qsTr("friends") })
                if (c.followers !== undefined)
                    out.push({ key: "followers", n: c.followers, about: c.followers === 1 ? qsTr("follower") : qsTr("followers") })
                if (c.following !== undefined)
                    out.push({ key: "following", n: c.following, about: qsTr("following") })
                return out
            }

            Item {
                id: count
                required property var modelData
                readonly property bool opens: facts.lists.indexOf(modelData.key) >= 0
                objectName: "personCount-" + modelData.key
                width: number.implicitWidth + 7 + word.implicitWidth + line.apart
                height: 30
                activeFocusOnTab: opens

                function open() {
                    if (opens)
                        facts.listRequested(modelData.key)
                }
                Accessible.role: opens ? Accessible.Button : Accessible.StaticText
                Accessible.name: PeopleWords.whole(modelData.n) + " " + modelData.about
                Accessible.onPressAction: open()
                Keys.onReturnPressed: open()
                Keys.onEnterPressed: open()
                Keys.onSpacePressed: open()

                Label {
                    id: number
                    y: facts.lineY - baselineOffset
                    text: PeopleWords.whole(count.modelData.n)
                    role: "hero"
                    font.pixelSize: 22
                    tabular: true
                }
                Label {
                    id: word
                    x: number.implicitWidth + 7
                    y: facts.lineY - baselineOffset
                    text: count.modelData.about
                    font.pixelSize: 14
                    font.underline: over.hovered
                    color: over.hovered ? Theme.text : Theme.textMuted
                }
                HoverHandler {
                    id: over
                    enabled: count.opens
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    enabled: count.opens
                    onTapped: count.open()
                }
                FocusRing { visible: count.activeFocus; anchors.margins: -5; anchors.rightMargin: line.apart - 5 }
            }
        }
        Repeater {
            id: things
            model: {
                const out = []
                const p = facts.profile
                if ((p.place || "").length > 0)
                    out.push({ key: "place", icon: "map-pin", text: p.place })
                const since = PeopleWords.joined(p.minecraft || 0, p.joined || 0)
                if (since.minecraft.length > 0)
                    out.push({ key: "minecraft", icon: "calendar", text: since.minecraft })
                if (since.portal.length > 0)
                    out.push({ key: "joined", icon: since.minecraft.length > 0 ? "" : "calendar", text: since.portal })
                if (facts.friendsSince > 0)
                    out.push({ key: "since", icon: "users", text: qsTr("Friends since %1").arg(PeopleWords.month(facts.friendsSince)) })
                const likes = PeopleLinks.likesLine(p.likes)
                if (likes.length > 0)
                    out.push({ key: "likes", icon: "pickaxe", text: likes })
                return out
            }

            Item {
                id: thing
                required property var modelData
                objectName: "personFact-" + modelData.key
                readonly property int lead: modelData.icon.length > 0 ? 22 : 0
                width: Math.min(lead + thingText.implicitWidth + line.apart, line.width)
                height: 30
                Icon {
                    visible: thing.lead > 0
                    y: facts.lineY - 12
                    name: thing.modelData.icon
                    size: 15
                    color: Theme.textDim
                }
                Label {
                    id: thingText
                    x: thing.lead
                    width: parent.width - x - line.apart
                    y: facts.lineY - baselineOffset
                    text: thing.modelData.text
                    textFormat: Text.PlainText
                    font.pixelSize: 14
                    color: Theme.textMuted
                }
            }
        }
    }
    Flow {
        width: parent.width
        spacing: 8
        visible: facts.links.length > 0

        Repeater {
            model: facts.links

            ProfileLink {
                required property var modelData
                objectName: "personLink-" + modelData.site
                site: modelData.label
                mark: modelData.site
                title: modelData.title
                verified: modelData.verified
                name: modelData.name
                address: modelData.address
                onClicked: {
                    if (modelData.address.length > 0) {
                        App.openExternal(modelData.address)
                        return
                    }
                    facts.copyRequested(modelData.name)
                    App.toast("success", qsTr("Copied %1").arg(modelData.name), "")
                }
            }
        }
    }
}

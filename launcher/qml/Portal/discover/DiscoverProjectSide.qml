import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util
import "store"

// The facts about a project, in one card: what it runs on, who made it, and
// where else to find it.
Rectangle {
    id: side

    property var hit: null
    property var project: null
    // The project's versions, which arrive on their own.
    property var versions: []
    readonly property bool hasMembers: project !== null && project.members !== undefined && project.members.length > 0
    // The instance installs go to, when there is one: what it already has is said so.
    property string contextId: ""

    signal projectRequested(string projectId)

    // What the version an install takes cannot run without.
    readonly property var needs: {
        if (versions.length === 0 || !hit || hit.type === "modpack" || Discover.revision < 0)
            return []
        const plan = Discover.plan(hit.id, contextId, "")
        const version = plan ? versions.find(v => v.id === plan.versionId) : null
        return version ? version.dependencies.filter(d => d.kind === "required") : []
    }

    height: column.implicitHeight + 36
    radius: Theme.radiusLg
    color: Theme.surface
    border.width: 1
    border.color: Theme.line

    component Heading: Label {
        width: parent ? parent.width : 0
        height: 22
        verticalAlignment: Text.AlignVCenter
        // Sentence case, like every group name in the shell.
        role: "group"
        color: Theme.textMuted
    }

    component Fact: Item {
        id: fact

        property string label
        property string value
        property color tone: Theme.text
        property string iconName: ""

        width: parent ? parent.width : 0
        height: 26

        Icon {
            visible: fact.iconName !== ""
            anchors.verticalCenter: parent.verticalCenter
            name: fact.iconName
            size: 14
            color: Theme.textDim
        }
        Label {
            x: fact.iconName !== "" ? 22 : 0
            anchors.verticalCenter: parent.verticalCenter
            text: fact.label
            color: Theme.textMuted
        }
        Label {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width * 0.62)
            horizontalAlignment: Text.AlignRight
            text: fact.value
            color: fact.tone
            role: "strong"
        }
    }

    component Rule: Rectangle {
        width: parent ? parent.width : 0
        height: 1
        color: Theme.line
    }

    function known(state) {
        return state === "required" || state === "optional" || state === "unsupported"
    }

    function sideText(state) {
        return state === "required" ? qsTr("Required") : state === "optional" ? qsTr("Optional") : qsTr("Not used")
    }

    Column {
        id: column
        x: 18
        y: 18
        width: parent.width - 36
        spacing: 4

        Heading {
            visible: side.needs.length > 0
            text: qsTr("Needs")
        }
        Repeater {
            model: side.needs

            Item {
                id: need

                required property var modelData

                readonly property var standing: Discover.revision >= 0 && side.contextId !== "" ? Discover.status(modelData.projectId, side.contextId) : ({ state: "" })
                readonly property var known: Discover.hit(modelData.projectId)

                width: column.width
                height: 36
                activeFocusOnTab: true

                Accessible.role: Accessible.Link
                Accessible.name: modelData.title
                Accessible.onPressAction: side.projectRequested(modelData.projectId)
                Keys.onReturnPressed: side.projectRequested(modelData.projectId)
                Keys.onEnterPressed: side.projectRequested(modelData.projectId)
                Keys.onSpacePressed: side.projectRequested(modelData.projectId)

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: -6
                    anchors.rightMargin: -6
                    radius: Theme.radius
                    color: needHover.hovered ? Theme.hover : "transparent"
                }
                HoverHandler {
                    id: needHover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: side.projectRequested(need.modelData.projectId)
                }
                FocusRing {
                    anchors.leftMargin: -6
                    anchors.rightMargin: -6
                    visible: need.activeFocus
                }
                DiscoverIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 26
                    source: need.known ? need.known.icon : ""
                    name: need.modelData.title
                }
                Label {
                    x: 36
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - mark.width - 8
                    text: need.modelData.title
                    role: "strong"
                }
                Label {
                    id: mark
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    // Installing brings it along, unless the instance has it already.
                    text: need.standing.state === "installed" || need.standing.state === "update" ? qsTr("Installed") : qsTr("Included")
                    role: "meta"
                    color: need.standing.state === "installed" || need.standing.state === "update" ? Theme.positive : Theme.textDim
                }
            }
        }
        Item { width: 1; height: 8; visible: side.needs.length > 0 }
        Rule { visible: side.needs.length > 0 }
        Item { width: 1; height: 8; visible: side.needs.length > 0 }

        // Nobody says it for a pack on GitHub, unless its file is named after it.
        readonly property bool runsKnown: side.hit !== null && (side.hit.gameVersions.length > 0 || side.hit.loaders.length > 0)

        Heading {
            visible: column.runsKnown
            text: qsTr("Works with")
        }
        Fact {
            visible: column.runsKnown
            iconName: "box"
            label: qsTr("Minecraft")
            value: side.hit ? Util.versionRange(side.hit.gameVersions) : ""
        }
        Item {
            width: parent.width
            height: loaderRow.height + 6
            visible: side.hit !== null && side.hit.loaders.length > 0

            Row {
                id: loaderRow
                spacing: 10
                height: 20

                Repeater {
                    model: side.hit ? side.hit.loaders : []

                    Label {
                        required property string modelData
                        text: Discover.loaderLabel(modelData)
                        role: "meta"
                        color: Theme.loaderColor(modelData)
                    }
                }
            }
        }
        Fact {
            iconName: "monitor"
            label: qsTr("On the client")
            // CurseForge does not say which side a project runs on.
            visible: side.hit !== null && side.known(side.hit.clientSide)
            value: side.hit ? side.sideText(side.hit.clientSide) : ""
            tone: side.hit && side.hit.clientSide === "unsupported" ? Theme.textDim : Theme.text
        }
        Fact {
            iconName: "server"
            label: qsTr("On a server")
            visible: side.hit !== null && side.known(side.hit.serverSide)
            value: side.hit ? side.sideText(side.hit.serverSide) : ""
            tone: side.hit && side.hit.serverSide === "unsupported" ? Theme.textDim : Theme.text
        }

        Item { width: 1; height: 8; visible: column.runsKnown }
        Rule { visible: column.runsKnown }
        Item { width: 1; height: 8; visible: column.runsKnown }

        Heading { text: qsTr("Details") }
        Fact {
            iconName: "scale"
            label: qsTr("License")
            visible: side.hit !== null && side.hit.license !== ""
            value: side.hit ? side.hit.license : ""
        }
        Fact {
            visible: side.hit !== null && side.hit.downloads >= 0
            iconName: "download"
            label: qsTr("Downloads")
            value: side.hit ? Util.fullCount(side.hit.downloads) : ""
        }
        Fact {
            visible: side.hit !== null && side.hit.follows >= 0
            height: visible ? 26 : 0
            iconName: side.hit && side.hit.source === "github" ? "star" : "heart"
            label: side.hit && side.hit.source === "github" ? qsTr("Stars") : qsTr("Follows")
            value: side.hit && side.hit.follows >= 0 ? Util.fullCount(side.hit.follows) : ""
        }
        Fact {
            iconName: "calendar"
            label: qsTr("Created")
            value: side.hit ? Util.day(side.hit.created) : ""
        }
        Fact {
            iconName: "history"
            label: qsTr("Updated")
            value: side.hit ? Util.day(side.hit.updated) : ""
        }

        // Only when the site names somebody: a heading over nothing is worse than none.
        Item { width: 1; height: 8; visible: side.hasMembers }
        Rule { visible: side.hasMembers }
        Item { width: 1; height: 8; visible: side.hasMembers }

        Heading {
            visible: side.hasMembers
            text: qsTr("Made by")
        }
        // Following is for the work, so it follows whoever the project belongs to: its owner, or their group.
        StoreFollow {
            visible: creator.key !== undefined
            width: parent.width
            creator: side.hit !== null ? Creators.makerOf(side.project !== null && !side.hit.authorId ? side.project : side.hit) : ({})
        }
        Repeater {
            model: side.project ? side.project.members : []

            Item {
                id: member

                required property var modelData

                width: column.width
                height: 40

                Avatar {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 30
                    name: member.modelData.name
                    image: member.modelData.avatar
                }
                Label {
                    x: 40
                    y: 3
                    width: parent.width - x
                    text: member.modelData.name
                    role: "strong"
                }
                Label {
                    x: 40
                    y: 21
                    width: parent.width - x
                    text: member.modelData.role
                    role: "small"
                    color: Theme.textDim
                }
            }
        }

        Item { width: 1; height: 8; visible: side.project !== null }
        Rule { visible: side.project !== null }
        Item { width: 1; height: 8; visible: side.project !== null }

        Heading {
            visible: side.project !== null
            text: qsTr("Links")
        }
        Repeater {
            model: side.project ? side.project.links : []

            Item {
                id: link

                required property var modelData

                readonly property var icons: ({ "site": "globe", "source": "code", "issues": "bug", "wiki": "book-open", "discord": "message-circle" })

                width: column.width
                height: 30
                activeFocusOnTab: true

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: -6
                    anchors.rightMargin: -6
                    radius: Theme.radius
                    color: linkHover.hovered ? Theme.hover : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }
                }
                HoverHandler {
                    id: linkHover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: App.openExternal(link.modelData.url)
                }
                FocusRing {
                    anchors.leftMargin: -6
                    anchors.rightMargin: -6
                    visible: link.activeFocus
                }
                Accessible.role: Accessible.Link
                Accessible.name: link.modelData.label
                Accessible.onPressAction: App.openExternal(link.modelData.url)
                Keys.onReturnPressed: App.openExternal(link.modelData.url)
                Keys.onEnterPressed: App.openExternal(link.modelData.url)
                Keys.onSpacePressed: App.openExternal(link.modelData.url)

                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: link.icons[link.modelData.kind] || "link"
                    size: 15
                    color: Theme.textMuted
                }
                Label {
                    x: 24
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 20
                    text: link.modelData.label
                }
                Icon {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    name: "external-link"
                    size: 13
                    color: Theme.textDim
                }
            }
        }
    }
}

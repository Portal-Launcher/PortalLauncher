import QtQuick
import Portal
import Portal.Backend

// The top of Discover: title, search, where to search, what kind of thing, and
// the bar that says where installs go when Discover was opened for an instance.
Item {
    id: header

    required property Item host

    property alias search: search
    property alias filtersButton: filtersButton

    readonly property bool hasContext: host.context !== null

    width: parent ? parent.width : 0
    height: host.headerHeight

    // Whole phrases for each kind: a kind's name put into "Search %1" came out with a small letter in German.
    function searchWords(type) {
        switch (type) {
        case "favorites": return qsTr("Search Favorites")
        case "modpack": return qsTr("Search modpacks")
        case "resourcepack": return qsTr("Search resource packs")
        case "shader": return qsTr("Search shaders")
        case "datapack": return qsTr("Search data packs")
        default: return qsTr("Search mods")
        }
    }
    // %1 is the instance that Discover was opened for.
    function searchForWords(type) {
        switch (type) {
        case "resourcepack": return qsTr("Search resource packs for %1")
        case "shader": return qsTr("Search shaders for %1")
        case "datapack": return qsTr("Search data packs for %1")
        default: return qsTr("Search mods for %1")
        }
    }

    Component.onCompleted: {
        if (search.text !== host.searchText)
            search.text = host.searchText
    }

    Label {
        id: title
        x: host.gutter
        y: 20
        text: qsTr("Discover")
        role: "display"
    }

    DiscoverSearchField {
        id: search
        objectName: "discoverSearch"
        x: (sideSwitch.visible ? sideSwitch.x + sideSwitch.width + 14 : title.x + title.width + 22)
        y: 22
        width: (sourceSwitch.visible ? sourceSwitch.x - 14 : header.width - host.gutter) - x
        placeholders: host.context !== null && !host.favorites ? [header.searchForWords(host.type).arg(host.context.name), header.searchWords(host.type), qsTr("Search")]
                                                               : [header.searchWords(host.type), qsTr("Search")]
        busy: host.busy
        onTextChanged: host.searchChanged(text)
        onAccepted: host.searchAccepted()
        Keys.onDownPressed: event => event.accepted = host.focusResults() !== false
    }

    // What was put together for the player, or everything on the sites. Things are added to an instance from everything
    // there is, and Favorites is a list of its own.
    Segmented {
        id: sideSwitch
        objectName: "discoverSide"
        visible: !host.favorites && !header.hasContext
        x: title.x + title.width + 22
        y: 27
        value: host.browsing || host.address ? "browse" : "front"
        options: [
            { value: "front", label: qsTr("For you"), icon: "sparkles", tip: qsTr("Picked for you") },
            { value: "browse", label: qsTr("Browse"), icon: "compass", tip: qsTr("Everything on Modrinth and CurseForge") }
        ]
        onPicked: v => host.showSide(v === "browse")
    }

    Segmented {
        id: sourceSwitch
        objectName: "discoverSource"
        // Favorites keeps both sites in one record, and the page for the player is made from both.
        visible: !host.favorites && !host.showFront
        anchors.right: parent.right
        anchors.rightMargin: host.gutter
        y: 27
        value: host.source
        options: [
            { value: "all", label: qsTr("All"), tip: qsTr("Search Modrinth and CurseForge") },
            { value: "modrinth", label: "Modrinth", tip: qsTr("Only Modrinth") },
            { value: "curseforge", label: "CurseForge", tip: qsTr("Only CurseForge") }
        ]
        onPicked: v => {
            host.source = v
            value = Qt.binding(() => host.source)
        }
    }

    // One pattern for the kinds of content, the same one the Instance page uses.
    Tabs {
        id: typeTabs
        objectName: "discoverTabs"
        x: host.gutter
        y: 78
        // The Filters button stands in the same line in a small window. Long words give way to it.
        width: host.usable - (filtersButton.visible ? filtersButton.width + 12 : 0)
        fits: true
        tabs: host.tabList
        current: host.type
        onPicked: key => {
            if (host.place !== null)
                host.navigate("discover", { type: key })
            else
                host.type = key
            current = Qt.binding(() => host.type)
        }
    }

    // The line under the tabs goes on under the button.
    Rectangle {
        visible: filtersButton.visible
        anchors.left: typeTabs.right
        anchors.right: filtersButton.right
        anchors.bottom: typeTabs.bottom
        height: 1
        color: Theme.line
    }

    Button {
        id: filtersButton
        objectName: "discoverFiltersButton"
        visible: (!host.wide || host.showFront) && !host.favorites
        anchors.right: parent.right
        anchors.rightMargin: host.gutter
        y: 78
        iconName: "sliders-horizontal"
        text: host.filterCount > 0 ? qsTr("Filters  %1").arg(host.filterCount) : qsTr("Filters")
        onClicked: host.toggleFilters()
    }

    // Says where installs go while Discover is open for one instance.
    Loader {
        id: contextLoader
        x: host.gutter
        y: 130
        width: host.usable
        height: 46
        active: header.hasContext
        sourceComponent: contextBar
    }

    Component {
        id: contextBar

        Rectangle {
            id: bar
            objectName: "discoverContext"
            radius: Theme.radiusLg
            // A step up from the page, outlined in the accent: colour as a line of light, not a fill.
            color: Theme.raised
            border.width: 1
            border.color: Theme.accentLine

            Accessible.role: Accessible.Grouping
            Accessible.name: host.context ? qsTr("Adding to %1, Minecraft %2, %3").arg(host.context.name).arg(host.context.mcVersion).arg(host.context.loader) : ""

            Rectangle {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                radius: 7
                color: Theme.sunken

                Image {
                    anchors.fill: parent
                    anchors.margins: 3
                    source: host.context ? host.context.icon : ""
                    sourceSize: Qt.size(48, 48)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
            }
            Label {
                id: addingTo
                x: 48
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Adding to")
                color: Theme.textMuted
            }
            Label {
                id: contextName
                anchors.left: addingTo.right
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, Math.max(60, contextTools.x - x - contextMeta.width - 24))
                text: host.context ? host.context.name : ""
                role: "strong"
                font.weight: Font.DemiBold
            }
            Row {
                id: contextMeta
                anchors.left: contextName.right
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Label {
                    text: host.context ? host.context.mcVersion : ""
                    role: "meta"
                    color: Theme.textMuted
                }
                Label {
                    text: host.context ? host.context.loader : ""
                    role: "meta"
                    color: host.context ? Theme.loaderColor(host.context.loader) : Theme.textDim
                }
            }

            Row {
                id: contextTools
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10

                // Newer builds of the mods this instance already has, installed as one job.
                Button {
                    id: updateAll
                    objectName: "discoverUpdateAll"

                    readonly property int count: Discover.revision >= 0 && host.contextId !== "" ? Discover.updateCount(host.contextId) : 0
                    readonly property var job: Discover.queue.length > 0 ? Discover.jobFor("updates:" + host.contextId, "") : null
                    readonly property bool running: job !== null && (job.phase === "queued" || job.phase === "working")

                    anchors.verticalCenter: parent.verticalCenter
                    visible: count > 0 || running
                    enabled: !running
                    size: "sm"
                    iconName: "refresh-cw"
                    text: running ? qsTr("Updating") : qsTr("Update all %Ln", "", count)
                    onClicked: Discover.updateAll(host.contextId)
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: host.compatOnly ? qsTr("Compatible only") : qsTr("Showing everything")
                    role: "small"
                    color: Theme.textMuted
                }
                Switch {
                    objectName: "discoverCompat"
                    anchors.verticalCenter: parent.verticalCenter
                    checked: host.compatOnly
                    Accessible.name: qsTr("Only show what works with this instance")
                    onClicked: {
                        host.compatOnly = !host.compatOnly
                        checked = Qt.binding(() => host.compatOnly)
                    }
                }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 1
                    height: 18
                    color: Theme.accentLine
                }
                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    extent: 30
                    iconName: "x"
                    iconSize: 15
                    tip: qsTr("Stop adding to this instance")
                    onClicked: host.leaveContext()
                }
            }
        }
    }
}

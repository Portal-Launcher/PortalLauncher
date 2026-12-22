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

    Component.onCompleted: {
        if (search.text !== host.searchText)
            search.text = host.searchText
    }

    Label {
        id: title
        x: host.gutter
        y: 25
        text: qsTr("Discover")
        role: "display"
    }

    DiscoverSearchField {
        id: search
        objectName: "discoverSearch"
        x: title.x + title.width + 22
        y: 22
        width: (sourceSwitch.visible ? sourceSwitch.x : header.width - host.gutter) - x - 14
        placeholderText: host.favorites ? qsTr("Search Favorites") : host.context !== null ? qsTr("Search %1 for %2").arg(host.typeLabel.toLowerCase()).arg(host.context.name) : qsTr("Search %1").arg(host.typeLabel.toLowerCase())
        busy: host.busy
        onTextChanged: host.searchChanged(text)
        onAccepted: host.searchAccepted()
        Keys.onDownPressed: event => event.accepted = host.focusResults() !== false
    }

    Segmented {
        id: sourceSwitch
        objectName: "discoverSource"
        // Favorites keeps both sites in one record; there is nothing to choose between.
        visible: !host.favorites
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
        width: host.usable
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
                    text: running ? qsTr("Updating") : count === 1 ? qsTr("Update 1 mod") : qsTr("Update all %1").arg(count)
                    onClicked: Discover.updateAll(host.contextId)
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: host.compatOnly ? qsTr("Only what works here") : qsTr("Showing everything")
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

import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// The filter list: a column beside the results on wide windows, the body of
// the Filters panel on narrow ones. Reads and changes the page's filters.
// Each group folds, long groups show their first few options, and your own
// game versions come first under their own label.
Flickable {
    id: filters

    required property Item host
    property bool allVersions: false
    property bool allCategories: false

    readonly property int shortList: 6
    readonly property var loaderOptions: Discover.loadersFor(host.type)
    readonly property bool locked: host.context !== null && host.compatOnly
    readonly property real rowWidth: width - 14

    // Categories that would still match something, plus any that are ticked.
    // With a search behind them the biggest come first.
    readonly property var categoryRows: {
        // Neither site says how many results a category would leave, so the real backend lists them all.
        const counting = Discover.hasFacetCounts !== false && !host.showFront && Discover.searchState === "ready"
        const out = []
        for (const c of Discover.categoriesFor(host.type)) {
            const n = Discover.facets[c.key] || 0
            const on = host.categories.indexOf(c.key) >= 0
            if (counting && n === 0 && !on)
                continue
            out.push({ key: c.key, label: c.label, count: counting ? n : -1, on: on })
        }
        if (counting)
            out.sort((a, b) => b.count - a.count || a.label.localeCompare(b.label))
        return out
    }
    readonly property var shownCategories: allCategories ? categoryRows : categoryRows.filter((r, i) => i < shortList || r.on)

    // Versions the library is actually played on come first, with how many
    // instances use each.
    readonly property var ownVersions: {
        const counts = {}
        for (const inst of Library.all)
            counts[inst.mcVersion] = (counts[inst.mcVersion] || 0) + 1
        return Object.keys(counts).filter(v => Discover.gameVersions.indexOf(v) >= 0).sort((a, b) => counts[b] - counts[a] || Discover.gameVersions.indexOf(a) - Discover.gameVersions.indexOf(b)).slice(0, 4).map(v => ({ version: v, instances: counts[v] }))
    }
    readonly property var otherVersions: {
        const own = ownVersions.map(o => o.version)
        const rest = Discover.gameVersions.filter(v => own.indexOf(v) < 0)
        const keep = ownVersions.length > 0 ? 3 : 6
        return allVersions ? rest : rest.filter((v, i) => i < keep || host.versions.indexOf(v) >= 0)
    }
    readonly property int hiddenVersions: Discover.gameVersions.length - ownVersions.length - otherVersions.length

    contentHeight: column.height + 24
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    SmoothWheel {
        flickable: filters
    }

    DiscoverFocusScroll {
        view: filters
    }

    ScrollBar.vertical: ScrollBar {}

    component Check: Item {
        id: check

        property string label
        property int count: -1
        property string note
        property bool on: false
        property color ink: Theme.text
        signal toggled()

        width: parent ? parent.width : 0
        height: 28

        CheckBox {
            id: box
            width: parent.width - (tally.visible ? tally.width + 8 : 0)
            anchors.verticalCenter: parent.verticalCenter
            text: check.label
            checked: check.on
            onClicked: {
                check.toggled()
                checked = Qt.binding(() => check.on)
            }
        }
        Label {
            id: tally
            visible: check.count >= 0 || check.note.length > 0
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: check.note.length > 0 ? check.note : check.count
            role: check.note.length > 0 ? "caption" : "small"
            tabular: true
            color: Theme.textDim
        }
    }

    Column {
        id: column
        width: filters.rowWidth
        spacing: 8

        // What an instance already has, left out of the results. It needs an instance to mean anything,
        // so without one it offers to pick one.
        Item {
            visible: filters.host.type !== "modpack" || filters.host.context !== null
            width: parent.width
            height: visible ? hideColumn.height + 8 : 0

            Column {
                id: hideColumn
                width: parent.width
                spacing: 6

                Item {
                    width: parent.width
                    height: 28
                    visible: filters.host.context !== null

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - hideSwitch.width - 8
                        text: qsTr("Hide what it has")
                        role: "strong"
                    }
                    Switch {
                        id: hideSwitch
                        objectName: "discoverHideInstalled"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        checked: filters.host.hideInstalled
                        onToggled: {
                            filters.host.setHideInstalled(checked)
                            checked = Qt.binding(() => filters.host.hideInstalled)
                        }
                        Accessible.name: qsTr("Hide what %1 already has").arg(filters.host.context ? filters.host.context.name : "")
                    }
                }
                Label {
                    visible: filters.host.context !== null
                    width: parent.width
                    wrapMode: Text.WordWrap
                    role: "small"
                    color: Theme.textMuted
                    text: !filters.host.context ? ""
                        : !filters.host.hideInstalled ? qsTr("Things %1 already has are shown, marked installed.").arg(filters.host.context.name)
                        : Discover.hiddenCount > 0 ? Format.count(Discover.hiddenCount, qsTr("1 it has is left out so far."), qsTr("%1 it has are left out so far."))
                        : qsTr("Nothing it has is in these results.")
                }
                Label {
                    visible: filters.host.context === null
                    width: parent.width
                    wrapMode: Text.WordWrap
                    role: "small"
                    color: Theme.textMuted
                    text: qsTr("Pick an instance to browse for, and what it already has can be hidden.")
                }
                Button {
                    id: pickButton
                    objectName: "discoverPickInstance"
                    visible: filters.host.context === null
                    size: "sm"
                    iconName: "layers"
                    trailingIconName: "chevron-down"
                    text: qsTr("Browse for an instance")
                    onClicked: pickMenu.popup(pickButton, 0, pickButton.height + 6)

                    LazyMenu {
                        id: pickMenu
                        prebuild: false
                        menu: Component {
                            Menu {
                                id: picker

                                Instantiator {
                                    // The ones played lately first; vanilla instances cannot take mods.
                                    model: Library.all.filter(i => filters.host.type !== "mod" || i.loader !== "Vanilla").sort((a, b) => b.lastPlayed - a.lastPlayed).slice(0, 12)
                                    delegate: MenuItem {
                                        required property var modelData
                                        text: modelData.name
                                        onTriggered: filters.host.navigate("discover", { instanceId: modelData.instanceId, type: filters.host.type })
                                    }
                                    onObjectAdded: (index, object) => picker.insertItem(index, object)
                                    onObjectRemoved: (index, object) => picker.removeItem(object)
                                }
                            }
                        }
                    }
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }

        DiscoverFilterSection {
            host: filters.host
            key: "categories"
            title: qsTr("Categories")
            active: filters.host.categories.length

            Repeater {
                model: filters.shownCategories

                Check {
                    required property var modelData
                    label: modelData.label
                    count: modelData.count
                    on: modelData.on
                    onToggled: filters.host.toggle("categories", modelData.key)
                }
            }
            Label {
                visible: filters.categoryRows.length === 0
                width: parent.width
                height: 28
                verticalAlignment: Text.AlignVCenter
                text: qsTr("None for these results")
                role: "small"
                color: Theme.textDim
            }
            Button {
                objectName: "discoverShowAllCategories"
                visible: filters.categoryRows.length > filters.shortList
                size: "sm"
                variant: "ghost"
                x: -10
                trailingIconName: filters.allCategories ? "chevron-up" : "chevron-down"
                text: filters.allCategories ? qsTr("Show fewer") : qsTr("Show all %1").arg(filters.categoryRows.length)
                onClicked: filters.allCategories = !filters.allCategories
            }
        }

        DiscoverFilterSection {
            host: filters.host
            key: "version"
            title: qsTr("Game version")
            active: filters.host.versions.length

            // With an instance to install to, version and loader are already decided.
            Column {
                visible: filters.locked
                width: parent.width
                spacing: 8
                topPadding: 2

                Label {
                    width: parent.width
                    text: filters.host.context ? (filters.loaderOptions.length > 0 && filters.host.type === "mod" ? qsTr("Set by %1: %2 on %3.").arg(filters.host.context.name).arg(filters.host.context.mcVersion).arg(filters.host.context.loader) : qsTr("Set by %1: %2.").arg(filters.host.context.name).arg(filters.host.context.mcVersion)) : ""
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
                Button {
                    size: "sm"
                    text: qsTr("Choose freely")
                    onClicked: filters.host.compatOnly = false
                }
            }
            Column {
                visible: !filters.locked
                width: parent.width

                Label {
                    visible: filters.ownVersions.length > 0
                    width: parent.width
                    height: 26
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Your versions")
                    role: "strong"
                    color: Theme.textMuted
                }
                Repeater {
                    model: filters.ownVersions

                    Check {
                        required property var modelData
                        label: modelData.version
                        note: Format.count(modelData.instances, qsTr("1 instance"), qsTr("%1 instances"))
                        on: filters.host.versions.indexOf(modelData.version) >= 0
                        onToggled: filters.host.toggle("versions", modelData.version)
                    }
                }
                // What the rule means: everything under it is not played on yet.
                Item {
                    visible: filters.ownVersions.length > 0
                    width: parent.width
                    height: 34

                    Rectangle {
                        y: 8
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Label {
                        y: 14
                        width: parent.width
                        height: 18
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("Other versions, newest first")
                        role: "caption"
                        color: Theme.textDim
                    }
                }
                Repeater {
                    model: filters.otherVersions

                    Check {
                        required property string modelData
                        label: modelData
                        on: filters.host.versions.indexOf(modelData) >= 0
                        onToggled: filters.host.toggle("versions", modelData)
                    }
                }
                Item { width: 1; height: 4 }
                Button {
                    objectName: "discoverShowAllVersions"
                    visible: filters.hiddenVersions > 0 || filters.allVersions
                    size: "sm"
                    variant: "ghost"
                    x: -10
                    trailingIconName: filters.allVersions ? "chevron-up" : "chevron-down"
                    text: filters.allVersions ? qsTr("Show fewer") : qsTr("Show all %1 versions").arg(Discover.gameVersions.length)
                    onClicked: filters.allVersions = !filters.allVersions
                }
            }
        }

        DiscoverFilterSection {
            host: filters.host
            key: "loader"
            title: qsTr("Loader")
            visible: filters.loaderOptions.length > 0 && !filters.locked
            active: filters.host.loaders.length

            Repeater {
                model: filters.locked ? [] : filters.loaderOptions

                Check {
                    required property var modelData
                    label: modelData.label
                    on: filters.host.loaders.indexOf(modelData.key) >= 0
                    onToggled: filters.host.toggle("loaders", modelData.key)
                }
            }
        }

        DiscoverFilterSection {
            host: filters.host
            key: "runs"
            title: qsTr("Runs on")
            summary: filters.host.environment === "client" ? qsTr("Client") : filters.host.environment === "server" ? qsTr("Server") : ""

            Item { width: 1; height: 2 }
            Segmented {
                id: environment
                value: filters.host.environment
                options: [
                    { value: "", label: qsTr("Any") },
                    { value: "client", label: qsTr("Client") },
                    { value: "server", label: qsTr("Server") }
                ]
                onPicked: v => {
                    filters.host.environment = v
                    value = Qt.binding(() => filters.host.environment)
                }
            }
            Item { width: 1; height: 6 }
        }

        Item {
            width: parent.width
            height: 30

            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 48
                text: qsTr("Open source only")
            }
            Switch {
                id: openSwitch
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                checked: filters.host.openSource
                Accessible.name: qsTr("Open source only")
                onClicked: {
                    filters.host.openSource = !filters.host.openSource
                    checked = Qt.binding(() => filters.host.openSource)
                }
            }
        }
    }
}

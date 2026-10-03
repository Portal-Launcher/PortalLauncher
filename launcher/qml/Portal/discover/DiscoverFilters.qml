import QtQuick
import Portal
import Portal.Backend

// The filter list: a column beside the results on wide windows, the body of
// the Filters panel on narrow ones. Reads and changes the page's filters.
Flickable {
    id: filters

    required property Item host
    property bool allVersions: false

    readonly property var loaderOptions: Discover.loadersFor(host.type)
    readonly property bool locked: host.context !== null && host.compatOnly
    readonly property real rowWidth: width - 14

    // Categories that would still match something, plus any that are ticked.
    readonly property var categoryRows: {
        const counting = !host.showFront && Discover.searchState === "ready"
        const out = []
        for (const c of Discover.categoriesFor(host.type)) {
            const n = Discover.facets[c.key] || 0
            const on = host.categories.indexOf(c.key) >= 0
            if (counting && n === 0 && !on)
                continue
            out.push({ key: c.key, label: c.label, count: counting ? n : -1 })
        }
        return out
    }

    // Versions the library is actually played on come first.
    readonly property var ownVersions: {
        const counts = {}
        for (const inst of Library.all)
            counts[inst.mcVersion] = (counts[inst.mcVersion] || 0) + 1
        return Object.keys(counts).filter(v => Discover.gameVersions.indexOf(v) >= 0).sort((a, b) => counts[b] - counts[a] || Discover.gameVersions.indexOf(a) - Discover.gameVersions.indexOf(b)).slice(0, 4)
    }
    readonly property var otherVersions: {
        const rest = Discover.gameVersions.filter(v => ownVersions.indexOf(v) < 0)
        return allVersions ? rest : rest.slice(0, ownVersions.length > 0 ? 3 : 6)
    }

    contentHeight: column.height + 20
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    SmoothWheel {
        flickable: filters
    }

    ScrollBar.vertical: ScrollBar {}

    component Heading: Label {
        height: 26
        verticalAlignment: Text.AlignVCenter
        role: "meta"
        color: Theme.textDim
    }

    component Check: Item {
        id: check

        property string label
        property int count: -1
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
            visible: check.count >= 0
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: check.count
            role: "small"
            tabular: true
            color: Theme.textDim
        }
    }

    Column {
        id: column
        width: filters.rowWidth
        spacing: 0

        Heading {
            text: qsTr("Categories")
        }
        Repeater {
            model: filters.categoryRows

            Check {
                required property var modelData
                label: modelData.label
                count: modelData.count
                on: filters.host.categories.indexOf(modelData.key) >= 0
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

        Item { width: 1; height: 18 }

        Heading {
            text: qsTr("Game version")
        }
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

            Repeater {
                model: filters.ownVersions

                Check {
                    required property string modelData
                    label: modelData
                    on: filters.host.versions.indexOf(modelData) >= 0
                    onToggled: filters.host.toggle("versions", modelData)
                }
            }
            Item {
                visible: filters.ownVersions.length > 0
                width: parent.width
                height: 13

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 1
                    color: Theme.line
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
                size: "sm"
                variant: "ghost"
                x: -10
                trailingIconName: filters.allVersions ? "chevron-up" : "chevron-down"
                text: filters.allVersions ? qsTr("Fewer versions") : qsTr("All %1 versions").arg(Discover.gameVersions.length)
                onClicked: filters.allVersions = !filters.allVersions
            }
        }

        Item { width: 1; height: 18; visible: filters.loaderOptions.length > 0 && !filters.locked }

        Heading {
            visible: filters.loaderOptions.length > 0 && !filters.locked
            text: qsTr("Loader")
        }
        Repeater {
            model: filters.locked ? [] : filters.loaderOptions

            Check {
                required property var modelData
                label: modelData.label
                on: filters.host.loaders.indexOf(modelData.key) >= 0
                onToggled: filters.host.toggle("loaders", modelData.key)
            }
        }

        Item { width: 1; height: 18 }

        Heading {
            text: qsTr("Runs on")
        }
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

        Item { width: 1; height: 20 }

        Item {
            width: parent.width
            height: 28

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

import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Everything the library can be filtered by, in one panel that hangs under the
// Filters button. The choices come from the library itself (the loaders and game
// versions it holds, with how many of each), so none of them leads to an empty page.
// It stays open while choices are made; Esc or a press outside closes it and the
// keyboard goes back to the button.
T.Popup {
    id: panel

    // The LibraryView, and the words for a filter (LibraryPage.filterLabel).
    property var view: null
    property var label: key => key
    readonly property FocusReturn keeper: FocusReturn { popup: panel }

    readonly property var flags: view ? view.facets.filter(f => f.kind === "flag" || f.kind === "kind") : []
    readonly property var loaders: view ? view.facets.filter(f => f.kind === "loader") : []
    readonly property var versions: view ? view.facets.filter(f => f.kind === "version") : []
    // A long tail of game versions folds after the commonest ones.
    property bool allVersions: false
    readonly property int versionFold: 12
    readonly property var shownVersions: {
        if (allVersions || versions.length <= versionFold + 2)
            return versions
        // The ones that are on always show, folded or not.
        const top = versions.slice().sort((a, b) => b.count - a.count).slice(0, versionFold).map(v => v.key)
        return versions.filter(v => top.indexOf(v.key) >= 0 || (view && view.hasFilter(v.key)))
    }

    width: 380
    implicitHeight: body.implicitHeight + topPadding + bottomPadding
    padding: 16
    topPadding: 14
    margins: 12
    focus: true
    modal: false
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
    transformOrigin: T.Popup.TopLeft

    enter: PopupEnter {}
    exit: PopupExit {}

    onOpened: Qt.callLater(() => {
        const first = body.nextItemInFocusChain(true)
        if (first && body.contains(body.mapFromItem(first, 0, 0)))
            first.forceActiveFocus(Qt.TabFocusReason)
    })
    // The keyboard goes back to what opened the panel.
    onAboutToShow: keeper.take()
    onClosed: {
        keeper.give()
        allVersions = false
    }

    background: Item {
        SoftShadow {
            anchors.fill: plate
            offset.y: 10
            radius: plate.radius
            blur: 32
            color: Theme.shadow
        }
        Rectangle {
            id: plate
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    component Section: Column {
        id: section

        property var host: null
        property string title
        property var facets: []
        default property alias extra: tail.data

        width: parent ? parent.width : 0
        spacing: 8
        visible: facets.length > 0

        // Hands the keyboard to the first chip whose key is not among `before`.
        function focusNew(before, reason) {
            for (let i = 0; i < chips.count; i++) {
                const chip = chips.itemAt(i)
                if (chip && before.indexOf(chip.modelData.key) < 0) {
                    chip.forceActiveFocus(reason)
                    return
                }
            }
        }

        Label {
            text: section.title
            role: "group"
            color: Theme.textMuted
        }
        Flow {
            width: parent.width
            spacing: 6

            Repeater {
                id: chips
                model: section.facets

                Chip {
                    required property var modelData
                    quiet: true
                    text: section.host ? section.host.label(modelData.key, modelData.label) : ""
                    count: modelData.count
                    checked: section.host !== null && section.host.view.filters.indexOf(modelData.key) >= 0
                    onClicked: {
                        section.host.view.toggleFilter(modelData.key)
                        checked = Qt.binding(() => section.host !== null && section.host.view.filters.indexOf(modelData.key) >= 0)
                    }
                    Accessible.name: qsTr("%1, %2").arg(text).arg(modelData.count)
                }
            }
            Item {
                id: tail
                width: childrenRect.width
                height: childrenRect.height
            }
        }
    }

    contentItem: Column {
        id: body
        spacing: 18

        Accessible.role: Accessible.Pane
        Accessible.name: qsTr("Filters")

        Section {
            host: panel
            title: qsTr("Show")
            facets: panel.flags
        }
        Section {
            host: panel
            title: qsTr("Loader")
            facets: panel.loaders
        }
        Section {
            id: versionSection
            host: panel
            title: qsTr("Game version")
            facets: panel.shownVersions

            Button {
                visible: !panel.allVersions && panel.shownVersions.length < panel.versions.length
                size: "sm"
                variant: "ghost"
                text: qsTr("%1 more").arg(panel.versions.length - panel.shownVersions.length)
                onClicked: {
                    // The button goes once they are all shown; the keyboard goes on to the first of the new ones.
                    const before = panel.shownVersions.map(v => v.key)
                    const reason = visualFocus ? Qt.TabFocusReason : Qt.MouseFocusReason
                    const had = activeFocus
                    panel.allVersions = true
                    if (had)
                        Qt.callLater(versionSection.focusNew, before, reason)
                }
            }
        }

        // What the choices add up to, and the one way to start over.
        Item {
            width: parent.width
            height: Theme.controlHeightSm

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: panel.view ? qsTr("%1 of %2 shown").arg(panel.view.foundCount).arg(Library.count) : ""
                role: "small"
                tabular: true
                color: Theme.textDim
            }
            Button {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: panel.view !== null && panel.view.filters.length > 0
                size: "sm"
                variant: "ghost"
                iconName: "x"
                text: qsTr("Clear filters")
                onClicked: {
                    // It goes with the filters; the keyboard goes back to the first choice.
                    const reason = visualFocus ? Qt.TabFocusReason : Qt.MouseFocusReason
                    const had = activeFocus
                    panel.view.clearFilters()
                    if (had)
                        Qt.callLater(() => {
                            const first = body.nextItemInFocusChain(true)
                            if (first && body.contains(body.mapFromItem(first, 0, 0)))
                                first.forceActiveFocus(reason)
                        })
                }
            }
        }
    }
}

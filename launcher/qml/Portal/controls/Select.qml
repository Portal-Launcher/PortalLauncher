import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Dropdown. model is a list of strings, or of objects when textRole is set.
T.ComboBox {
    id: control

    implicitHeight: Theme.controlHeight
    implicitWidth: 200
    leftPadding: 11
    rightPadding: 30
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.ComboBox
    Accessible.name: displayText

    // Optional. searchable puts a filter field on top of the list, for long
    // lists such as languages. popupWidth lets the list be wider than the control.
    property bool searchable: false
    // A list that turns searchable after it is built (its rows came in later) stays filtered:
    // the view keeps the delegate it was given, and the plain list can't use that one.
    property bool wasSearchable: false
    readonly property bool filtering: searchable || wasSearchable
    onSearchableChanged: if (searchable) wasSearchable = true
    property string searchPlaceholder: qsTr("Search")
    // What a row of a list of objects says at its end, small, in a searchable list.
    property string noteRole: ""
    property real popupWidth: 0
    property string filterText: ""
    property int filterCursor: 0
    // The rows are only listed while the list is open: a Select on a long list costs
    // nothing until somebody opens it.
    property bool listing: false
    readonly property var filtered: {
        const out = []
        if (!filtering || !listing)
            return out
        const needle = filterText.trim().toLowerCase()
        const n = count
        for (let i = 0; i < n; i++) {
            if (needle.length === 0 || textOf(i).toLowerCase().indexOf(needle) >= 0)
                out.push(i)
        }
        return out
    }

    // The text of a row straight from the model when it is a plain list. textAt()
    // makes the row's delegate to read it, which on a list of a thousand is most of a second.
    function textOf(i) {
        const m = model
        if (m !== null && m !== undefined && typeof m === "object" && m.length !== undefined) {
            const v = m[i]
            if (v === null || v === undefined)
                return ""
            if (typeof v === "object")
                return String(textRole ? (v[textRole] ?? "") : v)
            return String(v)
        }
        return textAt(i)
    }

    // The keys stay in the search field, so the lit row is moved from there and only brought into view.
    function moveCursor(by) {
        filterCursor = Math.max(0, Math.min(filtered.length - 1, filterCursor + by))
        if (filterCursor === 0)
            popup.list.positionViewAtBeginning()
        else
            popup.list.positionViewAtIndex(filterCursor, ListView.Contain)
    }

    function pickFiltered(row) {
        if (row < 0 || row >= filtered.length)
            return
        const picked = filtered[row]
        // Written the way the plain list does it: `currentIndex = picked` here would end the
        // caller's binding, and the control would go on showing this row whatever is in force.
        App.put(control, "currentIndex", picked)
        activated(picked)
        popup.close()
    }

    readonly property Component filterOption: T.ItemDelegate {
        id: hit

        required property int modelData
        required property int index

        width: ListView.view.width
        height: 32
        hoverEnabled: true
        highlighted: control.filterCursor === index
        onHoveredChanged: if (hovered) control.filterCursor = index
        onClicked: control.pickFiltered(index)

        contentItem: Item {
            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 40 - (note.text.length > 0 ? note.width + 12 : 0)
                text: control.textOf(hit.modelData)
                font.weight: control.currentIndex === hit.modelData ? Font.DemiBold : Font.Normal
            }
            Label {
                id: note
                anchors.right: parent.right
                anchors.rightMargin: 34
                anchors.verticalCenter: parent.verticalCenter
                text: control.noteRole.length > 0 && control.model && control.model[hit.modelData] ? control.model[hit.modelData][control.noteRole] || "" : ""
                role: "small"
                tabular: true
                color: Theme.textDim
            }
            Icon {
                visible: control.currentIndex === hit.modelData
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                name: "check"
                size: 14
                color: Theme.accentText
            }
        }
        background: Rectangle {
            radius: Theme.radiusSm
            color: hit.down ? Theme.pressed : hit.highlighted || hit.hovered ? Theme.hover : "transparent"
        }
    }

    readonly property Component filterHeader: Item {
        property alias field: filterField

        height: control.filtered.length === 0 ? 74 : 40

        SearchField {
            id: filterField
            objectName: "selectFilter"
            width: parent.width
            placeholderText: control.searchPlaceholder
            // With a controller, A picks the row that is lit and up and down move it; X types.
            property bool padPicks: true
            onTextChanged: {
                control.filterText = text
                control.filterCursor = 0
            }
            Keys.onDownPressed: control.moveCursor(1)
            Keys.onUpPressed: control.moveCursor(-1)
            Keys.onReturnPressed: control.pickFiltered(control.filterCursor)
            Keys.onEnterPressed: control.pickFiltered(control.filterCursor)
        }
        Label {
            visible: control.filtered.length === 0
            x: 10
            y: 46
            width: parent.width - 20
            text: qsTr("Nothing matches")
            color: Theme.textDim
        }
    }

    delegate: T.ItemDelegate {
        id: option

        required property var model
        required property int index

        width: ListView.view.width
        height: 32
        hoverEnabled: true
        highlighted: control.highlightedIndex === index

        contentItem: Item {
            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 40
                // A plain list (of strings, or of objects such as the library's instances) is read straight from the
                // list: a role on a list of objects is not something every Qt version hands the delegate.
                text: Array.isArray(control.model) || (control.model && typeof control.model === "object" && control.model.length !== undefined)
                      ? control.textOf(option.index)
                      : control.textRole ? option.model[control.textRole] : option.model.modelData
                font.weight: control.currentIndex === option.index ? Font.DemiBold : Font.Normal
            }
            Icon {
                visible: control.currentIndex === option.index
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                name: "check"
                size: 14
                color: Theme.accentText
            }
        }
        background: Rectangle {
            radius: Theme.radiusSm
            color: option.down ? Theme.pressed : option.highlighted ? Theme.hover : "transparent"
        }
    }

    contentItem: Label {
        verticalAlignment: Text.AlignVCenter
        text: control.displayText
        color: control.enabled ? Theme.text : Theme.textDisabled
    }

    indicator: Icon {
        x: control.width - width - 10
        anchors.verticalCenter: parent.verticalCenter
        name: "chevrons-up-down"
        size: 14
        color: Theme.textDim
    }

    background: Rectangle {
        radius: Theme.radius
        color: control.down || control.popup.visible ? Theme.pressed : control.hovered ? Theme.hover : Theme.raised
        border.width: 1
        border.color: control.popup.visible ? Theme.accentLine : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: control.visualFocus
        }
    }

    popup: T.Popup {
        readonly property alias list: rows

        y: control.height + 6
        width: Math.max(control.width, 160, control.popupWidth)
        implicitHeight: Math.min(contentItem.implicitHeight + 10, 320)
        padding: 5
        focus: control.filtering
        transformOrigin: T.Popup.Top
        onAboutToShow: {
            // A list wider than its control goes to the left where the window ends.
            const room = control.Window.width - control.mapToItem(null, 0, 0).x - width - 12
            x = width > control.width ? Math.min(0, room) : 0
            if (!control.filtering)
                return
            if (rows.delegate !== control.filterOption)
                rows.delegate = control.filterOption
            control.listing = true
            control.filterText = ""
            control.filterCursor = Math.max(0, control.filtered.indexOf(control.currentIndex))
        }
        onOpened: {
            if (!control.filtering || !search.item)
                return
            search.item.field.clear()
            search.item.field.forceActiveFocus()
            control.filterCursor = Math.max(0, control.filtered.indexOf(control.currentIndex))
            rows.positionViewAtIndex(control.filterCursor, ListView.Center)
        }
        onClosed: control.listing = false

        enter: PopupEnter {}
        exit: PopupExit {}

        contentItem: Item {
            implicitHeight: rows.y + rows.contentHeight

            // Beside the list and not its header: a list hands the keyboard to its current row whenever its rows
            // change, and the field would lose it at the first letter.
            Loader {
                id: search
                width: parent.width
                active: control.filtering
                sourceComponent: control.filterHeader
            }
            ListView {
                id: rows
                y: search.item ? search.item.height : 0
                width: parent.width
                height: parent.height - y
                clip: true
                model: control.filtering ? control.filtered : control.delegateModel

                // Assigning a delegate here, even null, makes the view drop the control's own
                // delegate model and the control loses its text. So only the filtered list gets one,
                // here or when it opens if it became searchable later.
                Component.onCompleted: {
                    if (control.searchable) {
                        control.wasSearchable = true
                        delegate = control.filterOption
                    }
                }
                currentIndex: control.filtering ? -1 : control.highlightedIndex
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
            }
        }
        background: Item {
            SoftShadow {
                anchors.fill: panel
                offset.y: 10
                radius: panel.radius
                blur: 32
                color: Theme.shadow
            }
            Rectangle {
                id: panel
                anchors.fill: parent
                radius: Theme.radiusLg
                color: Theme.raised
                border.width: 1
                border.color: Theme.lineStrong
            }
        }
    }
}

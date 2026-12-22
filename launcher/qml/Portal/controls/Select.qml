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
                width: parent.width - 40
                text: control.textOf(hit.modelData)
                font.weight: control.currentIndex === hit.modelData ? Font.DemiBold : Font.Normal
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

    readonly property Component filterHeader: Rectangle {
        property alias field: filterField

        width: ListView.view ? ListView.view.width : 0
        height: control.filtered.length === 0 ? 74 : 40
        z: 3
        color: Theme.raised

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
            Keys.onDownPressed: control.filterCursor = Math.min(control.filtered.length - 1, control.filterCursor + 1)
            Keys.onUpPressed: control.filterCursor = Math.max(0, control.filterCursor - 1)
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
        y: control.height + 6
        width: Math.max(control.width, 160, control.popupWidth)
        implicitHeight: Math.min(contentItem.implicitHeight + 10, 320)
        padding: 5
        focus: control.filtering
        transformOrigin: T.Popup.Top
        onAboutToShow: {
            if (!control.filtering)
                return
            if (contentItem.delegate !== control.filterOption)
                contentItem.delegate = control.filterOption
            control.listing = true
            control.filterText = ""
            control.filterCursor = Math.max(0, control.filtered.indexOf(control.currentIndex))
        }
        onOpened: {
            if (!control.filtering || !contentItem.headerItem)
                return
            contentItem.headerItem.field.clear()
            contentItem.headerItem.field.forceActiveFocus()
            control.filterCursor = Math.max(0, control.filtered.indexOf(control.currentIndex))
            contentItem.positionViewAtIndex(control.filterCursor, ListView.Center)
        }
        onClosed: control.listing = false

        enter: PopupEnter {}
        exit: PopupExit {}

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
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
            header: control.filtering ? control.filterHeader : null
            headerPositioning: control.filtering ? ListView.OverlayHeader : ListView.InlineHeader
            currentIndex: control.filtering ? control.filterCursor : control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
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

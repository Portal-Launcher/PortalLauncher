import QtQuick
import Portal
import Portal.Backend

// One thing that waits for the player, as the bell has it (Notices.asking), with the one press that settles it.
// Several alike are one row (item.type is "group", with what is inside in item.keys).
HomeRow {
    id: row

    property var item: null

    signal acted()

    // Mod updates go in from here, all of them at once.
    readonly property bool updates: item !== null && item.act === "update" && item.weight === "quiet" && item.fold === "updates"
    readonly property string kind: item === null ? "" : updates ? "updates" : String(item.key).startsWith("crash") || String(item.key).startsWith("group.crash") ? "crash" : item.act
    readonly property bool working: {
        const r = Updates.revision
        return updates && item.keys.some(key => Updates.runFor(key.slice("updates.".length)) !== null)
    }
    readonly property string person: item ? String(item.person || "") : ""
    readonly property string picture: item ? String(item.image || "") : ""
    readonly property string iconName: item && String(item.icon || "").length > 0 ? item.icon : kind === "crash" || kind === "fix" ? "triangle-alert" : kind === "answer" ? "mail" : "arrow-up"
    readonly property color tone: kind === "crash" ? Theme.danger : kind === "fix" ? Theme.warning : Theme.textMuted

    readonly property string title: item ? item.title : ""
    readonly property string detail: working ? qsTr("Updating now; the queue has each file") : item ? String(item.detail || "") : ""
    readonly property string action: !item ? "" : !updates ? item.button : item.keys.length > 1 ? qsTr("Update all") : qsTr("Update")
    readonly property string other: item && item.type !== "group" ? String(item.other || "") : ""
    // A question without a "Not now" is answered where it leads, not waved away.
    readonly property bool canPutAway: item !== null && other.length === 0 && item.act !== "answer" && !working
    // Which answer Enter gives; the arrows go from one to the other.
    property bool otherPicked: false
    onCurrentChanged: if (!current) otherPicked = false

    // The keyboard's press. It waits, as the button does, while the row is working.
    function press() {
        if (otherPicked)
            refuse()
        else if (button.enabled)
            row.acted()
    }
    function refuse() {
        Notices.refuse(item.key)
    }
    // Away here is away in the bell, until there is something new about it.
    function putAway() {
        if (other.length > 0)
            refuse()
        else if (canPutAway)
            Notices.putAwayAll(item.keys)
    }
    function turn(event, there) {
        event.accepted = other.length > 0 && otherPicked !== there
        if (!event.accepted)
            return
        otherPicked = there
        row.Accessible.announce(there ? other : action)
    }
    Keys.onRightPressed: event => turn(event, true)
    Keys.onLeftPressed: event => turn(event, false)

    // Portal's own sentences are read whole, on a second line where one is not enough; names of mods and packs are
    // a list, and a list is cut.
    readonly property bool sentence: item !== null && item.type !== "group" && item.act !== "update"
    readonly property bool tall: sentence && detailText.lineCount > 1

    implicitHeight: tall ? 78 : 60
    // The row does not take clicks, its button does; assistive tools press the row.
    clickable: false
    inner: button
    onActivated: row.acted()

    Accessible.role: Accessible.ListItem
    Accessible.name: title
    Accessible.description: detail

    Loader {
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 36
        height: 36
        sourceComponent: row.person.length > 0 ? face : tile

        Component {
            id: face
            HomeFace {
                size: 36
                name: row.person
                image: row.picture
            }
        }
        Component {
            id: tile
            Rectangle {
                radius: Theme.radius
                color: Theme.raised
                border.width: 1
                border.color: Theme.line

                Icon {
                    anchors.centerIn: parent
                    visible: row.picture.length === 0
                    name: row.iconName
                    size: 17
                    color: row.tone
                }
                Image {
                    visible: row.picture.length > 0
                    anchors.fill: parent
                    anchors.margins: 4
                    source: row.picture
                    sourceSize: Qt.size(64, 64)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
            }
        }
    }

    Label {
        id: titleText
        x: 58
        // With the list's rows all as tall as the tallest, the words stay in the middle of theirs.
        y: Math.round((row.height - 21 - detailText.height) / 2) - 2
        width: Math.max(40, buttons.x - 14 - x)
        text: row.title
        role: "strong"
    }
    Label {
        id: detailText
        x: 58
        y: titleText.y + 21
        width: Math.max(40, buttons.x - 14 - x)
        text: row.detail
        role: "small"
        tabular: true
        color: Theme.textMuted
        wrapMode: row.sentence ? Text.WordWrap : Text.NoWrap
        maximumLineCount: row.sentence ? 2 : 1
    }

    ProgressBar {
        visible: row.working
        x: 58
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 3
        width: Math.max(40, buttons.x - 14 - x)
        height: 3
        indeterminate: true
    }

    Row {
        id: buttons
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        IconButton {
            id: away
            objectName: "homePutAway"
            // It keeps its place, so the words beside it do not jump when the pointer comes.
            visible: row.canPutAway
            opacity: row.hot || row.current ? 1 : 0
            anchors.verticalCenter: parent.verticalCenter
            focusPolicy: Qt.NoFocus
            extent: 28
            iconName: "x"
            iconSize: 13
            tip: qsTr("Put away")
            onClicked: row.putAway()

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }
        Button {
            id: otherButton
            objectName: "homeAttentionOther"
            visible: row.other.length > 0
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            variant: "ghost"
            text: row.other
            focusPolicy: Qt.NoFocus
            Accessible.name: qsTr("%1: %2").arg(text).arg(row.title)
            onClicked: row.refuse()
            Accessible.onPressAction: clicked()

            FocusRing {
                visible: row.current && row.otherPicked
            }
        }
        Button {
            id: button
            objectName: "homeAttention-" + row.kind
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            // A button can name a mod, which can be long; the words beside it keep at least half the row.
            width: Math.min(implicitWidth, Math.round(row.width * 0.46))
            text: row.action
            busy: row.working
            enabled: !row.working
            focusPolicy: Qt.NoFocus
            Accessible.name: qsTr("%1: %2").arg(text).arg(row.title)
            onClicked: row.acted()
            Accessible.onPressAction: clicked()

            FocusRing {
                visible: row.current && row.other.length > 0 && !row.otherPicked
            }
        }
    }
}

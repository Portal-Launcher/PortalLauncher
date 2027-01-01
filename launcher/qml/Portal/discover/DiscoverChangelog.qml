import QtQuick
import Portal
import Portal.Backend
import "../instance/InstanceWords.js" as InstanceWords
import "DiscoverUtil.js" as Util

// The changelog tab: every version, newest first. The list comes without the
// changelogs, so the page is not held up by a megabyte of them; what a version
// changed is read from the site when its row is opened. The newest is open.
ListView {
    id: log

    property var hit: null
    property var versions: []
    // Where the version list stands: "loading", "ready" or "error".
    property string partState: "loading"
    // Why it could not be loaded: "rateLimited", "server" or "offline".
    property string problem: ""
    property int gutter: 28

    signal retryRequested()

    readonly property real columnWidth: Math.min(width - gutter * 2, 760)
    readonly property string sheet: "<style>ul { margin-top: 2px; margin-bottom: 2px; } li { margin-bottom: 3px; } a { color: " + Theme.accentText + "; }</style>"
    // Rows opened or closed by hand, by version id. The newest is open until it is closed.
    property var turned: ({})

    function isOpen(id, index) {
        return turned[id] !== undefined ? turned[id] : index === 0
    }

    function turn(id, index) {
        const next = Object.assign({}, turned)
        next[id] = !isOpen(id, index)
        turned = next
    }

    clip: true
    model: versions
    boundsBehavior: Flickable.StopAtBounds
    bottomMargin: 40
    spacing: 0
    cacheBuffer: 600

    // A tab stop of its own: the entries are plain text, so this is how the
    // keyboard reads down the list.
    activeFocusOnTab: true

    Accessible.role: Accessible.List
    Accessible.name: qsTr("Changelog")

    Keys.onPressed: event => scroller.key(event)

    SmoothWheel {
        flickable: log
    }

    DiscoverFocusScroll {
        id: scroller
        view: log
    }

    ScrollBar.vertical: ScrollBar {}

    // Parented to the view itself, since anything declared here scrolls with the list.
    FocusRing {
        parent: log
        anchors.margins: 2
        ringRadius: Theme.radiusLg
        visible: log.activeFocus
    }

    // Waiting for the versions to arrive.
    Column {
        visible: log.partState === "loading" && log.count === 0
        x: log.gutter
        spacing: 12

        Repeater {
            model: log.partState === "loading" && log.count === 0 ? 4 : 0

            Column {
                width: log.columnWidth
                spacing: 8

                Skeleton { width: 160; height: 16 }
                Skeleton { width: parent.width * 0.8; height: 12 }
                Skeleton { width: parent.width * 0.65; height: 12 }
            }
        }
    }
    DiscoverPartError {
        visible: log.partState === "error"
        x: log.gutter
        y: 4
        title: qsTr("The versions could not be loaded.")
        problem: log.problem
        said: log.hit ? Discover.siteProblem(log.hit.id, log.problem) : ""
        onRetryRequested: log.retryRequested()
    }
    EmptyState {
        visible: log.partState === "ready" && log.count === 0
        anchors.centerIn: parent
        iconName: "scroll-text"
        title: qsTr("No versions to show")
        detail: qsTr("Nothing has been published for this yet.")
    }

    delegate: Item {
        id: entry

        required property var modelData
        required property int index

        readonly property color channelColor: modelData.channel === "release" ? Theme.positive : modelData.channel === "beta" ? Theme.warning : Theme.danger
        readonly property bool open: log.isOpen(modelData.id, index)
        // Asked for the first time the row is open; the answer moves changelogRevision.
        readonly property var words: open && log.hit && Discover.changelogRevision >= 0 ? Discover.changelog(log.hit.id, modelData.id) : ({ state: "", html: "" })

        width: log.width
        height: head.y + head.height + (open ? wordsBox.height + 10 : 0) + 12

        Item {
            id: card
            x: log.gutter
            width: log.columnWidth
            height: parent.height

            Rectangle {
                visible: entry.index > 0
                width: parent.width
                height: 1
                color: Theme.line
            }
            Rectangle {
                id: headGround
                x: -8
                y: head.y - 4
                width: parent.width + 16
                height: head.height + 8
                radius: Theme.radius
                color: headPress.pressed ? Theme.pressed : headPress.containsMouse ? Theme.hover : "transparent"

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
            }
            Row {
                id: head
                y: 12
                height: 28
                spacing: 10

                Icon {
                    name: entry.open ? "chevron-down" : "chevron-right"
                    size: 15
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Rectangle {
                    width: 8
                    height: 8
                    radius: 4
                    color: entry.channelColor
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: entry.modelData.number
                    role: "title"
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: InstanceWords.channel(entry.modelData.channel)
                    role: "meta"
                    color: entry.channelColor
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: Util.day(entry.modelData.published)
                    role: "small"
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: Util.versionRange(entry.modelData.gameVersions)
                    role: "meta"
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            MouseArea {
                id: headPress
                objectName: "changelogRow" + entry.index
                x: -8
                width: parent.width + 16
                y: head.y - 4
                height: head.height + 8
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: entry.open ? qsTr("Hide what changed in %1").arg(entry.modelData.number) : qsTr("Show what changed in %1").arg(entry.modelData.number)
                Accessible.onPressAction: log.turn(entry.modelData.id, entry.index)
                onClicked: log.turn(entry.modelData.id, entry.index)
                Keys.onPressed: event => {
                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) && !event.isAutoRepeat) {
                        log.turn(entry.modelData.id, entry.index)
                        event.accepted = true
                    }
                }
                onActiveFocusChanged: if (activeFocus) log.positionViewAtIndex(entry.index, ListView.Contain)

                FocusRing {
                    ringRadius: Theme.radius
                    visible: headPress.activeFocus
                }
            }

            Item {
                id: wordsBox
                visible: entry.open
                x: 25
                y: head.y + head.height + 6
                width: parent.width - x
                height: entry.words.state === "ready" ? changes.implicitHeight : 46

                Column {
                    visible: entry.words.state === "loading"
                    width: parent.width
                    spacing: 8

                    Skeleton { width: parent.width * 0.7; height: 12 }
                    Skeleton { width: parent.width * 0.55; height: 12 }
                }
                DiscoverPartError {
                    visible: entry.words.state === "error"
                    title: qsTr("What changed could not be loaded.")
                    problem: log.problem
                    said: log.hit ? Discover.siteProblem(log.hit.id, log.problem) : ""
                    onRetryRequested: Discover.retryChangelog(log.hit.id, entry.modelData.id)
                }
                Label {
                    id: changes
                    visible: entry.words.state === "ready"
                    width: parent.width
                    text: entry.words.html !== "" ? log.sheet + entry.words.html : qsTr("The author didn't say what changed.")
                    textFormat: entry.words.html !== "" ? Text.RichText : Text.PlainText
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    color: entry.words.html !== "" ? Theme.textMuted : Theme.textDim
                    lineHeight: 1.25
                    onLinkActivated: link => App.openExternal(link)
                }
            }
        }
    }
}

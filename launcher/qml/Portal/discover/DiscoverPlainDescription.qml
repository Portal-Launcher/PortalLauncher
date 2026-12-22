import QtQuick
import Portal
import Portal.Backend
import "DiscoverUtil.js" as Util
import "store"

// The description tab where there is no browser: the author's text with its
// pictures sized to the column.
Flickable {
    id: desc

    property Item host: null
    property var hit: null
    property var project: null
    // Where the description itself stands. CurseForge sends it apart from the project.
    property string partState: "loading"
    property string problem: ""
    property int gutter: 28

    signal imageClicked(string url)
    signal retryRequested()
    signal shown()

    readonly property real mainWidth: Math.min(width >= 1200 ? 1040 : 840, width - gutter * 2)
    readonly property bool hasText: project !== null && partState === "ready"
    readonly property var blocks: hasText ? Util.blocks(project.description) : []
    onHasTextChanged: if (hasText) shown()
    readonly property string sheet: "<style>"
        + "a { color: " + Theme.accentText + "; }"
        + "h2 { font-size: 18px; font-weight: 600; margin-top: 18px; margin-bottom: 4px; }"
        + "h3 { font-size: 15px; font-weight: 600; margin-top: 12px; margin-bottom: 2px; }"
        + "p { margin-top: 4px; margin-bottom: 8px; }"
        + "li { margin-bottom: 4px; }"
        + "</style>"

    contentWidth: width
    contentHeight: textColumn.y + textColumn.height + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    bottomMargin: 0

    // A tab stop of its own, so the text can be read with the arrow keys even
    // when it holds nothing else to focus.
    activeFocusOnTab: true

    Accessible.role: Accessible.Document
    Accessible.name: qsTr("Description")

    Keys.onPressed: event => scroller.key(event)

    SmoothWheel {
        flickable: desc
    }

    DiscoverFocusScroll {
        id: scroller
        view: desc
    }

    ScrollBar.vertical: ScrollBar {}

    // Parented to the view itself, since anything declared here scrolls with the text.
    FocusRing {
        parent: desc
        anchors.margins: 2
        ringRadius: Theme.radiusLg
        visible: desc.activeFocus
    }

    Column {
        id: textColumn
        x: desc.gutter
        y: 4
        width: desc.mainWidth
        spacing: 6

        DiscoverPartError {
            visible: desc.partState === "error"
            title: qsTr("The description could not be loaded.")
            problem: desc.problem
            onRetryRequested: desc.retryRequested()
        }

        // Waiting for the text to arrive.
        Column {
            visible: !desc.hasText && desc.partState !== "error"
            width: parent.width
            spacing: 12

            Skeleton { width: parent.width * 0.92; height: 14 }
            Skeleton { width: parent.width * 0.84; height: 14 }
            Skeleton { width: parent.width * 0.9; height: 14 }
            Skeleton { width: parent.width; height: width * 0.5; radius: Theme.radiusLg }
            Skeleton { width: parent.width * 0.6; height: 14 }
            Skeleton { width: parent.width * 0.78; height: 14 }
        }

        Repeater {
            model: desc.blocks

            Loader {
                required property var modelData

                width: desc.mainWidth
                sourceComponent: modelData.kind === "image" ? picture : words

                Component {
                    id: words

                    Label {
                        width: desc.mainWidth
                        text: desc.sheet + modelData.html
                        textFormat: Text.RichText
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                        onLinkActivated: link => App.openExternal(link)
                    }
                }
                Component {
                    id: picture

                    Item {
                        id: figure
                        width: desc.mainWidth
                        // A picture that could not be had arrives as a single clear pixel and takes no room.
                        readonly property bool blank: shot.status === Image.Ready && shot.implicitWidth <= 1
                        // Never drawn larger than the picture itself: a badge stays a badge.
                        readonly property real shown: shot.status === Image.Ready ? Math.min(desc.mainWidth, shot.implicitWidth) : desc.mainWidth
                        height: blank ? 0 : shot.status === Image.Ready ? Math.round(shown * shot.implicitHeight / shot.implicitWidth) + 8 : Math.round(desc.mainWidth * 0.5)
                        visible: !blank
                        activeFocusOnTab: !blank

                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Open picture")
                        Accessible.onPressAction: desc.imageClicked(modelData.url)
                        Keys.onReturnPressed: desc.imageClicked(modelData.url)
                        Keys.onEnterPressed: desc.imageClicked(modelData.url)
                        Keys.onSpacePressed: desc.imageClicked(modelData.url)

                        Rectangle {
                            visible: shot.status !== Image.Ready
                            width: parent.width
                            height: parent.height - 8
                            radius: Theme.radiusLg
                            color: Theme.raised
                        }
                        Image {
                            id: shot
                            width: figure.shown
                            height: parent.height - 8
                            source: modelData.url
                            sourceSize: Qt.size(960, 960)
                            fillMode: Image.PreserveAspectFit
                            horizontalAlignment: Image.AlignLeft
                            smooth: implicitWidth >= width
                            asynchronous: true
                        }
                        MouseArea {
                            width: shot.paintedWidth
                            height: shot.paintedHeight
                            cursorShape: Qt.PointingHandCursor
                            onClicked: desc.imageClicked(modelData.url)
                        }
                        FocusRing {
                            anchors.fill: undefined
                            x: -3
                            y: -3
                            width: shot.paintedWidth + 6
                            height: shot.paintedHeight + 6
                            visible: figure.activeFocus
                            ringRadius: 4
                        }
                    }
                }
            }
        }
        Item {
            visible: after.there
            width: 1
            height: 18
        }
        StoreRelated {
            id: after
            width: parent.width
            height: implicitHeight
            host: desc.host
            hit: desc.hit
            wanted: desc.hasText && desc.enabled
        }
    }
}

import QtQuick
import Portal
import Portal.Backend
import "../home"
import "PeopleWords.js" as PeopleWords

// The top of a profile: the player in front of the pack they play most, by the picture its makers gave it, with their
// name, what they go by, their own words and what there is to do beside them. They stand from the knees up and reach over
// the upper edge. Without a pack to show they stand in one of Portal's own places, always the same one.
Item {
    id: banner

    property string uuid
    property string name
    property var badges: []
    property string goesBy: ""
    property string pronouns: ""
    property string words: ""
    property string standing: ""       // what they do now, or how the two of you stand
    property bool playing: false
    property var pack: null            // { key, seconds? }
    property color tone: Theme.accent
    property alias figure: figure
    property alias actions: actionSlot.data
    property bool own: false           // your own page, as you see it: the badges lead to choosing them
    property bool aside: false         // they show an older skin or a cape: there is a way back

    signal packOpened()
    signal figureBack()

    readonly property bool narrow: width < 620
    readonly property int pad: narrow ? 20 : width < 900 ? 26 : 34
    readonly property int over: narrow ? 14 : 26        // how far the head reaches over the edge
    readonly property int figureWidth: Math.round(narrow ? width * 0.62 : Math.max(240, Math.min(430, width * 0.36)))
    readonly property int wordsWidth: narrow ? width - 2 * pad : width - pad - figureWidth - 8

    readonly property var about: pack && pack.key && People.revision >= 0 ? People.pack(pack.key) : ({})
    readonly property bool known: about.state === "ready"
    readonly property string picture: known && String(about.picture || "").length > 0 ? String(about.picture)
        : Scenes.picture(Scenes.suited(known ? pack.key : uuid, known ? about.title || "" : ""))

    // How far the dark reaches: to the end of the badges, which are dark things themselves.
    readonly property real darkTo: narrow || badgeRow.width <= 0 || width <= 0 ? 0.34
        : Math.max(0.34, Math.min(0.62, (pad + (hero.under ? 0 : badgeRow.x) + badgeRow.width) / width))

    implicitHeight: over + Math.max(narrow ? 440 : Math.min(400, Math.max(330, width * 0.34)), block.height + pad * 2 + (narrow ? 200 : 20))

    HomeArt {
        id: art
        y: banner.over
        width: parent.width
        height: parent.height - y
        source: banner.picture
        radius: Theme.radiusXl
        zoom: 1
        scrim: 0
        side: 0
        focusY: 0.4
    }
    // Dark where the words are, clear where the picture and the player are.
    Rectangle {
        anchors.fill: art
        radius: art.radius
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, banner.narrow ? 0.3 : 0.86) }
            GradientStop { position: banner.darkTo; color: Theme.alpha(Theme.obsidian, banner.narrow ? 0.2 : 0.7) }
            GradientStop { position: banner.darkTo + 0.26; color: Theme.alpha(Theme.obsidian, 0.1) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0) }
        }
    }
    Rectangle {
        anchors.fill: art
        radius: art.radius
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0) }
            GradientStop { position: banner.narrow ? 0.3 : 0.45; color: Theme.alpha(Theme.obsidian, 0) }
            GradientStop { position: banner.narrow ? 0.62 : 1; color: Theme.alpha(Theme.obsidian, banner.narrow ? 0.84 : 0.66) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, banner.narrow ? 0.94 : 0.66) }
        }
        border.width: 1
        border.color: Theme.onArtRim
    }

    ProfileFigureLit {
        id: figure
        x: banner.narrow ? Math.round((banner.width - width) / 2) : banner.width - width - Math.round(banner.width * 0.02)
        width: banner.figureWidth
        height: banner.narrow ? Math.max(200, art.y + block.y + 20) : banner.height - 1
        name: banner.name
    }
    // Their legs go into the dark at the foot of the picture, where the words are in a narrow window.
    Rectangle {
        visible: banner.narrow
        x: 1
        width: parent.width - 2
        y: figure.height - height
        height: 90
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.8) }
        }
    }
    Button {
        objectName: "personFigureBack"
        visible: banner.aside
        x: figure.x + Math.round((figure.width - width) / 2)
        y: figure.height - height - 14
        onArt: true
        size: "sm"
        iconName: "rotate-ccw"
        text: qsTr("As they look now")
        onClicked: banner.figureBack()
    }

    Column {
        id: block
        x: banner.pad
        y: banner.height - height - banner.pad - (banner.narrow ? 0 : 2)
        width: banner.wordsWidth
        spacing: 0

        // The pack in the picture, and the way to it.
        Label {
            id: packLine
            objectName: "personBannerPack"
            visible: banner.known
            height: visible ? 24 : 0
            width: Math.min(implicitWidth, parent.width)
            text: !banner.known ? "" : banner.pack.seconds > 0 ? qsTr("In %1, %2").arg(banner.about.title).arg(PeopleWords.hoursLong(banner.pack.seconds)) : qsTr("In %1").arg(banner.about.title)
            color: Theme.onArt
            font.underline: packHover.hovered
            activeFocusOnTab: visible
            Accessible.role: Accessible.Link
            Accessible.name: text
            Accessible.onPressAction: banner.packOpened()
            Keys.onReturnPressed: banner.packOpened()
            Keys.onEnterPressed: banner.packOpened()
            Keys.onSpacePressed: banner.packOpened()

            HoverHandler { id: packHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: banner.packOpened() }
            FocusRing { visible: packLine.activeFocus; anchors.margins: -4 }
        }

        // The name as large as there is room for, the badges beside it as things.
        Item {
            id: hero
            readonly property int most: banner.narrow ? 52 : 78
            readonly property real full: nameSize.advanceWidth(banner.name) + banner.name.length * 0.5 + 6
            readonly property bool under: badgeRow.width > 0 && full * 0.6 > width - badgeRow.width - 16
            // The face has much air over and under its letters. The row is as high as the letters are.
            readonly property int foot: Math.round(most * 1.0)
            readonly property int line: Math.round(most * 1.2)
            width: parent.width
            height: line + (under ? 70 : 0)

            Label {
                id: heroName
                objectName: "personName"
                width: Math.min(hero.full, parent.width - (badgeRow.width > 0 && !hero.under ? badgeRow.width + 16 : 0))
                y: hero.foot - baselineOffset
                text: banner.name
                role: "hero"
                // A name is written the way its owner writes it.
                font.capitalization: Font.MixedCase
                font.pixelSize: hero.most
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 24
                color: Theme.onArt
                Accessible.role: Accessible.Heading
            }
            FontMetrics {
                id: nameSize
                font.family: Theme.fontDisplay
                font.pixelSize: hero.most
            }
            BadgeShelf {
                id: badgeRow
                x: hero.under ? -4 : heroName.width + 16
                y: hero.under ? hero.line + 4 : Math.round(hero.foot - hero.most * 0.42 - height / 2)
                badges: banner.badges
                size: 64
                tone: banner.tone
                own: banner.own
                onArt: true
            }
        }

        // What they go by, under the name they play under.
        Row {
            visible: banner.goesBy.length > 0 || banner.pronouns.length > 0
            height: visible ? 30 : 0
            spacing: 10

            Label {
                id: goesByLabel
                objectName: "personGoesBy"
                visible: text.length > 0
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
                width: Math.min(implicitWidth, block.width - (pronounsLabel.visible ? pronounsLabel.width + 10 : 0))
                text: banner.goesBy
                textFormat: Text.PlainText
                role: "heading"
                color: Theme.onArt
            }
            Label {
                id: pronounsLabel
                objectName: "personPronouns"
                visible: text.length > 0
                y: goesByLabel.visible ? goesByLabel.y + goesByLabel.baselineOffset - baselineOffset : 10
                text: banner.pronouns
                textFormat: Text.PlainText
                font.pixelSize: 14
                color: Theme.onArtMuted
            }
        }
        Label {
            objectName: "personWordsShown"
            visible: text.length > 0
            width: Math.min(parent.width, 560)
            topPadding: 6
            text: banner.words
            textFormat: Text.PlainText
            font.pixelSize: 15
            color: Theme.onArt
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            maximumLineCount: 6
            lineHeight: 1.25
        }
        Label {
            objectName: "personStanding"
            visible: text.length > 0
            width: parent.width
            topPadding: 8
            text: banner.standing
            role: "strong"
            color: banner.playing ? Theme.onArt : Theme.onArtMuted
        }
        Item {
            id: actionSlot
            width: parent.width
            height: childrenRect.height > 0 ? childrenRect.height + 16 : 0
        }
    }
}

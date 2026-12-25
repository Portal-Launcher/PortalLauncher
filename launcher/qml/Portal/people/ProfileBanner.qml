import QtQuick
import "../home/Shade.js" as Shade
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
    property var facts: []             // where they are and since when: [{ key, icon, text }]
    property string standing: ""       // what they do now, or how the two of you stand
    property bool playing: false
    property var pack: null            // { key, seconds? }
    property string scene: ""          // one of Portal's places they chose instead
    property color tone: Theme.accent
    property alias figure: figure
    property alias actions: actionSlot.data
    property bool own: false           // your own page, as you see it: the badges lead to choosing them

    // While you write, the form that holds it: the lines below are then written where they stand.
    property var form: null
    readonly property bool writing: form !== null
    // Your own page: a line can be pointed at and pressed to change it.
    property bool changeable: false

    signal packOpened()
    signal changeRequested(string line)

    // The keyboard goes to one of the lines: as, words or place.
    // Called before writing begins: the name stays where it is, and the card grows under it.
    property real nameAt: -1
    function hold() { nameAt = block.y + hero.y }
    onNarrowChanged: nameAt = -1
    onWritingChanged: if (!writing) nameAt = -1
    readonly property bool held: writing && nameAt >= 0
    function take(line) {
        if (!writing)
            return
        if (line === "words")
            wordsField.item.take()
        else
            (line === "place" ? placeField.item : asFields.item.first).forceActiveFocus(Qt.TabFocusReason)
    }

    readonly property bool narrow: width < 620
    readonly property int pad: narrow ? 20 : width < 900 ? 26 : 34
    readonly property int over: narrow ? 14 : 26        // how far the head reaches over the edge
    readonly property int figureWidth: Math.round(narrow ? width * 0.62 : Math.max(240, Math.min(430, width * 0.36)))
    readonly property int wordsWidth: narrow ? width - 2 * pad : width - pad - figureWidth - 8

    readonly property var about: pack && pack.key && People.revision >= 0 ? People.pack(pack.key) : ({})
    readonly property bool known: about.state === "ready"
    readonly property string picture: scene.length > 0 && Scenes.names.indexOf(scene) >= 0 ? Scenes.picture(Scenes.names.indexOf(scene)) : known && String(about.picture || "").length > 0 ? String(about.picture)
        : Scenes.picture(Scenes.suited(known ? pack.key : uuid, known ? about.title || "" : ""))
    // The dark behind the words, in the picture's own colour.
    readonly property color shade: Shade.of(Feed.picturesRead >= 0 ? Feed.colorOf(picture) : Theme.obsidian, Theme.obsidian)

    // Its owner can turn it off when they choose the background; then the picture is shown as it is.
    property bool shadow: true
    readonly property real shadeOver: shadow ? 1 : 0

    // How far the dark reaches: to the end of the badges, which are dark things themselves, of their words
    // and of the facts.
    readonly property real darkTo: {
        if (narrow || width <= 0)
            return 0.34
        const badges = badgeRow.width > 0 ? (hero.under ? 0 : badgeRow.x) + badgeRow.width : 0
        return Math.max(0.34, Math.min(0.62, (pad + Math.max(badges, writing ? Math.min(560, block.width) : 0, factGrid.visible ? factGrid.width : 0, wordsShown.visible ? wordsShown.contentWidth : 0)) / width))
    }

    readonly property real least: over + (narrow ? 440 : Math.min(400, Math.max(330, width * 0.34)))
    implicitHeight: held ? Math.max(least, nameAt - hero.y + block.height + pad + 2) : Math.max(least, over + block.height + pad * 2 + (narrow ? 200 : 20))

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
        opacity: banner.shadeOver
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(banner.shade, banner.narrow ? 0.3 : 0.86) }
            GradientStop { position: banner.darkTo; color: Theme.alpha(banner.shade, banner.narrow ? 0.2 : 0.7) }
            GradientStop { position: banner.darkTo + 0.26; color: Theme.alpha(banner.shade, 0.1) }
            GradientStop { position: 1; color: Theme.alpha(banner.shade, 0) }
        }
    }
    Rectangle {
        anchors.fill: art
        radius: art.radius
        opacity: banner.shadeOver
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(banner.shade, 0) }
            GradientStop { position: banner.narrow ? 0.3 : 0.45; color: Theme.alpha(banner.shade, 0) }
            GradientStop { position: banner.narrow ? 0.62 : 1; color: Theme.alpha(banner.shade, banner.narrow ? 0.84 : 0.66) }
            GradientStop { position: 1; color: Theme.alpha(banner.shade, banner.narrow ? 0.94 : 0.66) }
        }
    }
    Rectangle {
        anchors.fill: art
        radius: art.radius
        color: "transparent"
        border.width: 1
        border.color: Theme.onArtRim
    }

    ProfileFigureLit {
        id: figure
        x: banner.narrow ? Math.round((banner.width - width) / 2) : banner.width - width - Math.round(banner.width * 0.02)
        width: banner.figureWidth
        // As high as the card, but never so high that the arms no longer fit in the width: then they stand lower.
        readonly property real most: Math.round(banner.figureWidth * 1.3)
        height: banner.narrow ? Math.max(200, art.y + block.y + 20) : Math.min(banner.height - 1, most)
        y: banner.narrow ? 0 : banner.height - 1 - height
        name: banner.name
    }
    // Their legs go into the dark at the foot of the picture, where the words are in a narrow window.
    Rectangle {
        visible: banner.narrow
        x: 1
        width: parent.width - 2
        y: figure.height - height
        height: 90
        opacity: banner.shadeOver
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(banner.shade, 0) }
            GradientStop { position: 1; color: Theme.alpha(banner.shade, 0.8) }
        }
    }
    Column {
        id: block
        x: banner.pad
        y: banner.held ? banner.nameAt - hero.y : banner.height - height - banner.pad - (banner.narrow ? 0 : 2)
        width: banner.wordsWidth
        spacing: 0

        // The pack in the picture, and the way to it.
        Label {
            id: packLine
            objectName: "personBannerPack"
            visible: banner.known && banner.scene.length === 0
            height: visible ? 24 : 0
            width: Math.min(implicitWidth, parent.width)
            text: !banner.known ? "" : banner.pack.seconds > 0 ? qsTr("In %1, %2").arg(banner.about.title).arg(PeopleWords.hoursLong(banner.pack.seconds)) : qsTr("In %1").arg(banner.about.title)
            color: Theme.onArt
            font.weight: Font.Medium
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
            readonly property bool under: badgeRow.width > 0 && full * 0.9 > width - badgeRow.width - 16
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
                own: banner.own && (banner.writing || banner.changeable && (People.mine.badges || []).some(b => b.isNew))
                onArt: true
            }
        }

        // What they go by, under the name they play under.
        Loader {
            id: asFields
            active: banner.writing
            visible: active
            x: -10
            width: Math.min(parent.width, 560) + 10
            height: active ? 42 : 0
            sourceComponent: Item {
                readonly property Item first: goesByField
                ProfileField {
                    id: goesByField
                    objectName: "editAs"
                    y: 4
                    width: Math.round((parent.width - 8) * 0.6)
                    enabled: !banner.form.locked
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    maximumLength: 24
                    text: banner.form.draft.as
                    placeholderText: qsTr("Add a nickname")
                    Accessible.name: qsTr("Nickname")
                    onTextEdited: banner.form.set("as", text)
                }
                ProfileField {
                    objectName: "editPronouns"
                    x: goesByField.width + 8
                    y: 4
                    width: parent.width - x
                    enabled: !banner.form.locked
                    font.pixelSize: 14
                    maximumLength: 20
                    text: banner.form.draft.pronouns
                    placeholderText: qsTr("Add pronouns")
                    Accessible.name: qsTr("Pronouns")
                    onTextEdited: banner.form.set("pronouns", text)
                }
            }
        }
        Row {
            visible: !banner.writing && (banner.goesBy.length > 0 || banner.pronouns.length > 0)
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
                Loader {
                    active: banner.changeable
                    anchors.fill: parent
                    sourceComponent: ProfilePen { what: qsTr("Change your nickname"); onPressed: banner.changeRequested("as") }
                }
            }
            Label {
                id: pronounsLabel
                objectName: "personPronouns"
                visible: text.length > 0
                y: goesByLabel.visible ? goesByLabel.y + goesByLabel.baselineOffset - baselineOffset : 10
                text: banner.pronouns
                textFormat: Text.PlainText
                font.pixelSize: 14
                font.weight: Font.Medium
                color: Theme.onArt
            }
        }
        Loader {
            id: wordsField
            active: banner.writing
            visible: active
            x: -10
            width: Math.min(parent.width, 560) + 10
            sourceComponent: ProfileWordsField {
                enabled: !banner.form.locked
                value: banner.form.draft.words
                onWritten: text => banner.form.set("words", text)
            }
        }
        Item { width: 1; height: 8; visible: banner.writing }
        Loader {
            id: placeField
            active: banner.writing
            visible: active
            x: -10
            width: Math.min(parent.width, 330) + 10
            height: active ? 34 : 0
            sourceComponent: ProfileField {
                objectName: "editPlace"
                iconName: "map-pin"
                enabled: !banner.form.locked
                font.pixelSize: 14
                maximumLength: 40
                text: banner.form.draft.place
                placeholderText: qsTr("Add a location")
                Accessible.name: qsTr("Location")
                onTextEdited: banner.form.set("place", text)
            }
        }
        Label {
            id: wordsShown
            objectName: "personWordsShown"
            visible: text.length > 0 && !banner.writing
            width: Math.min(parent.width, 560)
            topPadding: 6
            // Your own page asks for one, nobody else sees that.
            text: banner.words.length > 0 || !banner.changeable ? banner.words : qsTr("Add a description")
            textFormat: Text.PlainText
            font.pixelSize: 15
            font.weight: Font.Medium
            color: Theme.onArt
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            maximumLineCount: 6
            lineHeight: 1.25
            Loader {
                active: banner.changeable
                anchors.fill: parent
                sourceComponent: ProfilePen { what: qsTr("Change your description"); onPressed: banner.changeRequested("words") }
            }
        }
        // Where they are and since when. Two beside two, so the four stand in order in every language; in one row when it is
        // short enough, and under each other when there is no room for two.
        Grid {
            id: factGrid
            objectName: "personFacts"
            readonly property int most: Math.min(block.width, 600)
            readonly property var wide: {
                const out = []
                for (let i = 0; i < factList.count; i++)
                    out.push(factList.itemAt(i) ? factList.itemAt(i).implicitWidth : 0)
                return out
            }
            readonly property real inRow: wide.reduce((sum, w) => sum + w, 0) + columnSpacing * Math.max(0, wide.length - 1)
            readonly property real inPairs: [0, 1].reduce((sum, side) => sum + Math.max(0, ...wide.filter((w, i) => i % 2 === side)), columnSpacing)
            visible: factList.count > 0
            topPadding: 12
            bottomPadding: 2
            columnSpacing: 24
            rowSpacing: 7
            columns: inRow <= most ? Math.max(1, wide.length) : inPairs <= most ? 2 : 1

            Repeater {
                id: factList
                model: banner.facts

                Item {
                    id: fact
                    required property var modelData
                    objectName: "personFact-" + modelData.key
                    implicitWidth: 23 + factText.implicitWidth
                    implicitHeight: factText.implicitHeight
                    width: Math.min(implicitWidth, factGrid.most)

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: fact.modelData.icon
                        size: 15
                        color: Theme.onArt
                        Accessible.ignored: true
                    }
                    Label {
                        id: factText
                        x: 23
                        width: parent.width - x
                        text: fact.modelData.text
                        textFormat: Text.PlainText
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        color: Theme.onArt
                    }
                    Loader {
                        active: banner.changeable && fact.modelData.key === "place"
                        anchors.fill: parent
                        sourceComponent: ProfilePen { what: qsTr("Change your location"); onPressed: banner.changeRequested("place") }
                    }
                }
            }
        }
        Label {
            objectName: "personStanding"
            visible: text.length > 0
            width: parent.width
            topPadding: factGrid.visible ? 14 : 8
            text: banner.standing
            role: "strong"
            color: Theme.onArt
        }
        Item {
            id: actionSlot
            width: parent.width
            height: childrenRect.height > 0 ? childrenRect.height + 16 : 0
        }
    }
}

import QtQuick
import Portal
import Portal.Backend
import "ReviewWords.js" as Words

// Up to three words for an answer already given, one press each: what everybody together says of a project is made of
// these. Offered where a thumb was just pressed, with a few that fit first; nothing has to be sent.
//
//     RateWords { hit: ({ id: "AANobbMI", type: "mod" }) }
Flow {
    id: words

    property var hit: null
    property bool all: false

    readonly property var mine: hit && Reviews.revision >= 0 ? Reviews.mine(hit) : ({})
    readonly property bool given: mine.answer > 0
    readonly property var chosen: (mine.tags || []).slice(0, 3)
    // What speaks for it comes first with a yes, what speaks against it with a no.
    readonly property var offered: {
        if (!given)
            return []
        const against = ["buggy", "unfinished", "heavy", "needs-time", "hard"]
        const list = Words.tagsFor(hit.type)
        const cons = list.filter(t => against.indexOf(t) >= 0)
        const pros = list.filter(t => against.indexOf(t) < 0)
        const inOrder = mine.answer > 1 ? pros.concat(cons) : cons.concat(pros)
        return all ? inOrder : inOrder.filter((t, i) => i < 6 || chosen.indexOf(t) >= 0)
    }

    function toggle(tag) {
        Reviews.describe(hit, chosen.indexOf(tag) >= 0 ? chosen.filter(t => t !== tag) : chosen.concat([tag]))
    }

    spacing: 6
    visible: given

    Repeater {
        model: words.offered
        Chip {
            required property string modelData
            objectName: "rateWord"
            checkable: false
            checked: words.chosen.indexOf(modelData) >= 0
            enabled: checked || words.chosen.length < 3
            text: Words.tag(modelData)
            onClicked: words.toggle(modelData)
        }
    }
    Chip {
        objectName: "rateWordsMore"
        visible: words.given && !words.all
        checkable: false
        quiet: true
        text: qsTr("More words")
        onClicked: words.all = true
    }
}

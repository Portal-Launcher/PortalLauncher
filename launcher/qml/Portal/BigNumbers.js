.pragma library

// A big count the way people read it: 1.2 million, or 120万 where people count in ten thousands. From a million on;
// smaller ones are written out.

// Japanese, Chinese and Korean have words for 10^4 and 10^8 and none for a million, so there it is not the unit's
// translation that is needed but another number in front. They are told by their word for a billion.
const tenThousands = { "十億": ["万", "億"], "十亿": ["万", "亿"], "십억": ["만", "억"] }

function said(n, digits) {
    return n.toLocaleString(Qt.locale(), "f", digits)
}

function inBillions(n) {
    return Math.round(n / 1e6) >= 1000
}

// The figure and its unit apart, for a tile that sets the unit smaller: ["1.2", "million"].
function parts(n) {
    const units = tenThousands[qsTr("billion")]
    // The bigger unit begins where the smaller one would round up to it: 1.0 billion, not 1,000 million.
    if (units)
        return Math.round(n / 1e4) >= 1e4 ? [n >= 1e10 ? said(Math.round(n / 1e8), 0) : said(Math.round(n / 1e7) / 10, 1), units[1]] : [said(Math.round(n / 1e4), 0), units[0]]
    if (inBillions(n))
        return [said(Math.round(n / 1e8) / 10, 1), qsTr("billion")]
    return [n >= 1e8 ? said(Math.round(n / 1e6), 0) : said(Math.round(n / 1e5) / 10, 1), qsTr("million")]
}

function whole(n) {
    const [figure, unit] = parts(n)
    if (tenThousands[qsTr("billion")])
        return figure + unit
    return inBillions(n) ? qsTr("%1 billion").arg(figure) : qsTr("%1 million").arg(figure)
}

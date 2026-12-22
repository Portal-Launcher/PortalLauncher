// SPDX-License-Identifier: GPL-3.0-only
#include "CleanHtml.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QStringView>
#include <QTextDocumentFragment>
#include <QUrl>

#include "WebAddress.h"

namespace CleanHtml {

namespace {

bool isLetter(QChar c)
{
    return (c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('A') && c <= QLatin1Char('Z'));
}

struct Tag {
    QString name;
    bool closing = false;
    QHash<QString, QString> attributes;
    // Where the page goes on after it
    qsizetype end = 0;
};

// Reads the tag that starts at `at`, the way a browser does: a quoted value may hold a ">". False when it never ends.
bool readTag(QStringView html, qsizetype at, Tag* tag)
{
    qsizetype i = at + 1;
    tag->closing = html.at(i) == QLatin1Char('/');
    if (tag->closing)
        i++;
    const qsizetype size = html.size();
    qsizetype from = i;
    while (i < size && !html.at(i).isSpace() && html.at(i) != QLatin1Char('/') && html.at(i) != QLatin1Char('>'))
        i++;
    tag->name = html.mid(from, i - from).toString().toLower();
    while (i < size) {
        while (i < size && (html.at(i).isSpace() || html.at(i) == QLatin1Char('/')))
            i++;
        if (i >= size)
            return false;
        if (html.at(i) == QLatin1Char('>')) {
            tag->end = i + 1;
            return true;
        }
        from = i;
        // an attribute may start with "=", and is then called that
        i++;
        while (i < size && !html.at(i).isSpace() && html.at(i) != QLatin1Char('/') && html.at(i) != QLatin1Char('>') && html.at(i) != QLatin1Char('='))
            i++;
        const QString name = html.mid(from, i - from).toString().toLower();
        while (i < size && html.at(i).isSpace())
            i++;
        QString value;
        if (i < size && html.at(i) == QLatin1Char('=')) {
            i++;
            while (i < size && html.at(i).isSpace())
                i++;
            if (i >= size)
                return false;
            const QChar quote = html.at(i);
            if (quote == QLatin1Char('"') || quote == QLatin1Char('\'')) {
                const qsizetype close = html.indexOf(quote, i + 1);
                if (close < 0)
                    return false;
                value = html.mid(i + 1, close - i - 1).toString();
                i = close + 1;
            } else {
                from = i;
                while (i < size && !html.at(i).isSpace() && html.at(i) != QLatin1Char('>'))
                    i++;
                value = html.mid(from, i - from).toString();
            }
        }
        // The first one counts, as in a browser
        if (!tag->attributes.contains(name))
            tag->attributes.insert(name, value);
    }
    return false;
}

// The value with its entities read: "&amp;" is "&", and "&#102;ile:" is "file:".
QString plainValue(const QString& value)
{
    if (!value.contains(QLatin1Char('&')))
        return value.trimmed();
    // Only entities are left for it to read, so there is nothing in here it could fetch
    QString text = value;
    text.replace(QLatin1Char('<'), QLatin1String("&lt;"));
    return QTextDocumentFragment::fromHtml(text).toPlainText().trimmed();
}

// What a tag becomes; the ones that are not here lose the tag and keep their words.
const QHash<QString, QString>& kept()
{
    static const QHash<QString, QString> tags = [] {
        QHash<QString, QString> out;
        for (const char* same : { "a",  "b",  "big", "blockquote", "br", "center", "cite", "code", "dd", "del", "dfn", "div",  "dl",    "dt",    "em",    "hr", "i",  "ins", "kbd",
                                  "li", "ol", "p",   "pre",        "s",  "samp",   "small", "span", "strike", "strong", "sub", "sup", "table", "tbody", "td", "tfoot", "th", "thead", "tr", "tt", "u",  "ul",  "var" })
            out.insert(QString::fromLatin1(same), QString::fromLatin1(same));
        // A page inside a page: its largest heading is one step below the window's own
        for (const char* high : { "h1", "h2" })
            out.insert(QString::fromLatin1(high), QStringLiteral("h2"));
        for (const char* low : { "h3", "h4", "h5", "h6" })
            out.insert(QString::fromLatin1(low), QStringLiteral("h3"));
        return out;
    }();
    return tags;
}

// What goes with everything in it: it is not something to read.
bool dropsContent(const QString& name)
{
    static const QSet<QString> names = { "script", "style",    "svg",      "math",  "iframe", "video",  "audio",    "canvas",
                                         "object", "applet",   "form",     "head",  "title",  "select", "textarea", "template",
                                         "map",    "noframes", "frameset", "xmp" };
    return names.contains(name);
}

// The place after the end tag of `name`, or -1 without one.
qsizetype afterEndTag(const QString& html, const QString& name, qsizetype from)
{
    const QString end = QStringLiteral("</") + name;
    while ((from = html.indexOf(end, from, Qt::CaseInsensitive)) >= 0) {
        const qsizetype next = from + end.size();
        if (next >= html.size())
            return html.size();
        const QChar c = html.at(next);
        if (c == QLatin1Char('>') || c == QLatin1Char('/') || c.isSpace()) {
            const qsizetype close = html.indexOf(QLatin1Char('>'), next);
            return close < 0 ? html.size() : close + 1;
        }
        from = next;
    }
    return -1;
}

QString layout(const Tag& tag, const QString& name)
{
    QString out;
    static const QSet<QString> aligned = { "p", "div", "h2", "h3", "td", "th", "tr", "table" };
    static const QStringList ways = { "left", "center", "right", "justify" };
    if (aligned.contains(name)) {
        const qsizetype way = ways.indexOf(tag.attributes.value(QStringLiteral("align")).trimmed().toLower());
        if (way >= 0)
            out += QStringLiteral(" align=\"") + ways.at(way) + QLatin1Char('"');
    }
    auto number = [&](const QString& key, int most) {
        bool ok = false;
        const int value = tag.attributes.value(key).trimmed().toInt(&ok);
        if (ok && value > 0 && value <= most)
            out += QLatin1Char(' ') + key + QStringLiteral("=\"") + QString::number(value) + QLatin1Char('"');
    };
    if (name == QLatin1String("td") || name == QLatin1String("th")) {
        number(QStringLiteral("colspan"), 50);
        number(QStringLiteral("rowspan"), 200);
    } else if (name == QLatin1String("ol")) {
        number(QStringLiteral("start"), 100000);
    }
    return out;
}

// How large a picture is meant to be: a number, or a share of the page's width.
QString sizeOf(const Tag& tag)
{
    QString out;
    for (const QString& key : { QStringLiteral("width"), QStringLiteral("height") }) {
        QString value = tag.attributes.value(key).trimmed().toLower();
        if (value.endsWith(QLatin1String("px")))
            value.chop(2);
        const bool share = value.endsWith(QLatin1Char('%'));
        bool ok = false;
        const int number = (share ? value.chopped(1) : value).toInt(&ok);
        if (ok && number > 0 && number <= (share ? 100 : 10000))
            out += QLatin1Char(' ') + key + QStringLiteral("=\"") + QString::number(number) + (share ? QStringLiteral("%\"") : QStringLiteral("\""));
    }
    return out;
}

}  // namespace

bool isWeb(const QString& address)
{
    return isWebAddress(QUrl(address));
}

QString rebuilt(const QString& html, const Picture& picture, Sizes sizes)
{
    QString out;
    out.reserve(html.size());
    // For each link that is open: whether it was kept, so its end goes when it went.
    QList<bool> links;
    // A page can be written to be slow: tags that never end, each read to the end of the page. After this many the rest
    // is words. The same for tags whose end is looked for and is not there.
    int unended = 0;
    constexpr int kMostUnended = 100;
    QSet<QString> endless;
    qsizetype at = 0;
    while (at < html.size()) {
        const qsizetype open = html.indexOf(QLatin1Char('<'), at);
        if (open < 0) {
            out += QStringView(html).mid(at);
            break;
        }
        out += QStringView(html).mid(at, open - at);
        const QChar next = open + 1 < html.size() ? html.at(open + 1) : QChar();
        const QChar second = open + 2 < html.size() ? html.at(open + 2) : QChar();
        if (next == QLatin1Char('!') || next == QLatin1Char('?')) {
            // A comment, a doctype or a processing instruction
            const bool comment = QStringView(html).mid(open).startsWith(QLatin1String("<!--"));
            const qsizetype close = html.indexOf(comment ? QStringLiteral("-->") : QStringLiteral(">"), open + 2);
            at = close < 0 ? html.size() : close + (comment ? 3 : 1);
            continue;
        }
        Tag tag;
        const bool starts = unended < kMostUnended && (isLetter(next) || (next == QLatin1Char('/') && isLetter(second)));
        const bool read = starts && readTag(html, open, &tag);
        if (!read) {
            unended += starts ? 1 : 0;
            out += QLatin1String("&lt;");
            at = open + 1;
            continue;
        }
        at = tag.end;

        if (dropsContent(tag.name)) {
            if (!tag.closing && !endless.contains(tag.name)) {
                const qsizetype after = afterEndTag(html, tag.name, at);
                if (after >= 0)
                    at = after;
                else if (tag.name == QLatin1String("script") || tag.name == QLatin1String("style"))
                    at = html.size();
                else
                    endless.insert(tag.name);
            }
            continue;
        }
        if (tag.name == QLatin1String("summary")) {
            out += tag.closing ? QLatin1String("</b></p>") : QLatin1String("<p><b>");
            continue;
        }
        if (tag.name == QLatin1String("img")) {
            const QString address = plainValue(tag.attributes.value(QStringLiteral("src")));
            const QString shown = !tag.closing && picture && isWeb(address) ? picture(address) : QString();
            if (!shown.isEmpty())
                out += QStringLiteral("<img src=\"") + shown.toHtmlEscaped() + QLatin1Char('"') + (sizes == Sizes::Kept ? sizeOf(tag) : QString()) + QStringLiteral(" />");
            continue;
        }
        const QString name = kept().value(tag.name);
        if (name.isEmpty())
            continue;
        if (name == QLatin1String("a")) {
            if (tag.closing) {
                if (!links.isEmpty() && links.takeLast())
                    out += QLatin1String("</a>");
                continue;
            }
            const QString address = plainValue(tag.attributes.value(QStringLiteral("href")));
            links.append(isWeb(address));
            // Links that do not lead to a web page lose the link and keep their words
            if (links.constLast())
                out += QStringLiteral("<a href=\"") + QUrl(address).toString(QUrl::FullyEncoded).toHtmlEscaped() + QStringLiteral("\">");
            continue;
        }
        if (tag.closing) {
            if (name != QLatin1String("br") && name != QLatin1String("hr"))
                out += QStringLiteral("</") + name + QLatin1Char('>');
            continue;
        }
        out += QLatin1Char('<') + name + layout(tag, name);
        out += name == QLatin1String("br") || name == QLatin1String("hr") ? QLatin1String(" />") : QLatin1String(">");
    }
    return out;
}

}  // namespace CleanHtml

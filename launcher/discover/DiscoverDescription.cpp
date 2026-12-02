// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverParse.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextDocumentFragment>
#include <QUrl>

#include "Markdown.h"

namespace Discovery {
namespace {

QString attribute(const QString& tag, const QString& name)
{
    const QRegularExpression pattern(QStringLiteral(R"rx((?:\s)%1\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))rx").arg(name),
                                     QRegularExpression::CaseInsensitiveOption);
    const auto match = pattern.match(tag);
    for (int i = 1; i <= 3; i++) {
        if (!match.captured(i).isNull())
            return QTextDocumentFragment::fromHtml(match.captured(i)).toPlainText();
    }
    return {};
}

QString webUrl(QString text)
{
    if (text.startsWith(QLatin1String("//")))
        text.prepend(QLatin1String("https:"));
    const QUrl url(text);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() ||
        (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http")))
        return {};
    return url.toString(QUrl::FullyEncoded);
}

QString dimension(const QString& value)
{
    static const QRegularExpression length(QStringLiteral(R"(^\d+(?:\.\d+)?(?:px|%|em|rem)?$)"));
    const QString clean = value.trimmed().toLower();
    return length.match(clean).hasMatch() ? clean : QString();
}

QString style(const QString& text)
{
    QStringList out;
    for (const QString& rule : text.split(QLatin1Char(';'))) {
        const qsizetype colon = rule.indexOf(QLatin1Char(':'));
        if (colon < 0)
            continue;
        const QString key = rule.left(colon).trimmed().toLower();
        const QString value = rule.mid(colon + 1).trimmed().toLower();
        if ((key == QLatin1String("width") || key == QLatin1String("height") || key == QLatin1String("max-width") ||
             key == QLatin1String("max-height")) && (value == QLatin1String("auto") || !dimension(value).isEmpty()))
            out.append(key + QLatin1Char(':') + value);
        else if (key == QLatin1String("text-align") && (value == QLatin1String("center") || value == QLatin1String("left") || value == QLatin1String("right")))
            out.append(key + QLatin1Char(':') + value);
        else if (key == QLatin1String("display") && (value == QLatin1String("inline") || value == QLatin1String("inline-block") || value == QLatin1String("block")))
            out.append(key + QLatin1Char(':') + value);
    }
    return out.join(QLatin1Char(';'));
}

bool trustedPlayer(const QString& address)
{
    const QUrl url(address);
    static const QSet<QString> youtube = { "www.youtube.com", "youtube.com", "www.youtube-nocookie.com", "youtube-nocookie.com" };
    static const QRegularExpression youtubePath(QStringLiteral(R"(^/embed/[A-Za-z0-9_-]+$)"));
    static const QRegularExpression vimeoPath(QStringLiteral(R"(^/video/\d+$)"));
    return url.scheme() == QLatin1String("https") &&
           ((youtube.contains(url.host()) && youtubePath.match(url.path()).hasMatch()) ||
            (url.host() == QLatin1String("player.vimeo.com") && vimeoPath.match(url.path()).hasMatch()));
}

}  // namespace

QString projectDescriptionHtml(const QString& body, bool isMarkdown)
{
    QString html = isMarkdown ? markdownToHTML(body, true) : body;
    const auto flags = QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption;
    html.remove(QRegularExpression(QStringLiteral(R"(<!--.*?-->|<(script|style|svg|object|form|template)\b[^>]*>.*?</\1\s*>)"), flags));

    // Rebuild tags from an allowlist. In particular, author scripts, handlers,
    // stylesheets, forms and arbitrary frames never reach the browser.
    static const QSet<QString> allowed = { "a", "p", "div", "span", "center", "img", "picture", "br", "hr", "h1", "h2", "h3", "h4", "h5", "h6",
                                           "strong", "b", "em", "i", "u", "s", "del", "sub", "sup", "blockquote", "pre", "code", "kbd",
                                           "ul", "ol", "li", "table", "thead", "tbody", "tfoot", "tr", "td", "th", "details", "summary", "video", "source", "iframe" };
    static const QSet<QString> voidTags = { "img", "br", "hr", "source" };
    static const QRegularExpression tagPattern(QStringLiteral(R"rx(<\s*(/?)\s*([a-zA-Z][a-zA-Z0-9]*)\b(?:"[^"]*"|'[^']*'|[^'">])*>)rx"));
    QString out;
    qsizetype last = 0;
    auto tags = tagPattern.globalMatch(html);
    while (tags.hasNext()) {
        const auto match = tags.next();
        // Escape stray angle brackets while retaining the author's entities.
        auto text = html.mid(last, match.capturedStart() - last);
        out += text.replace(QLatin1String("<"), QLatin1String("&lt;")).replace(QLatin1String(">"), QLatin1String("&gt;"));
        last = match.capturedEnd();
        const QString tag = match.captured();
        const QString name = match.captured(2).toLower();
        if (!allowed.contains(name))
            continue;
        if (!match.captured(1).isEmpty()) {
            if (!voidTags.contains(name))
                out += QStringLiteral("</") + name + QLatin1Char('>');
            continue;
        }
        QString attrs;
        auto add = [&attrs](const QString& key, const QString& value) {
            if (!value.isEmpty())
                attrs += QLatin1Char(' ') + key + QStringLiteral("=\"") + value.toHtmlEscaped() + QLatin1Char('"');
        };
        if (name == QLatin1String("a")) {
            const QString href = attribute(tag, QStringLiteral("href"));
            add(QStringLiteral("href"), href.startsWith(QLatin1Char('#')) ? href : webUrl(href));
            add(QStringLiteral("rel"), QStringLiteral("noopener noreferrer"));
        }
        if (name == QLatin1String("img") || name == QLatin1String("source") || name == QLatin1String("video") || name == QLatin1String("iframe")) {
            const QString src = webUrl(attribute(tag, QStringLiteral("src")));
            if (name == QLatin1String("iframe") && !trustedPlayer(src))
                continue;
            add(QStringLiteral("src"), src);
            if (name == QLatin1String("img"))
                add(QStringLiteral("alt"), attribute(tag, QStringLiteral("alt")));
            if (name == QLatin1String("video")) {
                add(QStringLiteral("poster"), webUrl(attribute(tag, QStringLiteral("poster"))));
                attrs += QStringLiteral(" controls playsinline preload=\"metadata\"");
                if (QRegularExpression(QStringLiteral(R"(\sloop(?:\s|=|>|/))"), flags).match(tag).hasMatch())
                    attrs += QStringLiteral(" loop");
            }
            if (name == QLatin1String("iframe"))
                attrs += QStringLiteral(" sandbox=\"allow-scripts allow-same-origin allow-presentation\" allow=\"fullscreen; encrypted-media; picture-in-picture\" referrerpolicy=\"strict-origin-when-cross-origin\" allowfullscreen");
        }
        for (const auto& key : { "width", "height" })
            add(QLatin1String(key), dimension(attribute(tag, QLatin1String(key))));
        add(QStringLiteral("style"), style(attribute(tag, QStringLiteral("style"))));
        const QString align = attribute(tag, QStringLiteral("align")).toLower();
        if (align == QLatin1String("center") || align == QLatin1String("left") || align == QLatin1String("right"))
            add(QStringLiteral("align"), align);
        add(QStringLiteral("title"), attribute(tag, QStringLiteral("title")));
        const QString id = attribute(tag, QStringLiteral("id"));
        if (QRegularExpression(QStringLiteral(R"(^[A-Za-z][A-Za-z0-9_-]*$)")).match(id).hasMatch())
            add(QStringLiteral("id"), id);
        out += QLatin1Char('<') + name + attrs + QLatin1Char('>');
    }
    out += html.mid(last).replace(QLatin1String("<"), QLatin1String("&lt;")).replace(QLatin1String(">"), QLatin1String("&gt;"));
    return out.trimmed();
}
}  // namespace Discovery

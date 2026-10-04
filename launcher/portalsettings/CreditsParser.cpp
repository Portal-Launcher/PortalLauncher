// SPDX-License-Identifier: GPL-3.0-only
#include "CreditsParser.h"

#include <QRegularExpression>

namespace PortalSettings {

namespace {

// The text of a snippet of the document: tags out, the few entities it uses back to characters.
QString plain(const QString& html)
{
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    QString text = html;
    text.remove(tag);
    text.replace(QLatin1String("&lt;"), QLatin1String("<"));
    text.replace(QLatin1String("&gt;"), QLatin1String(">"));
    text.replace(QLatin1String("&quot;"), QLatin1String("\""));
    text.replace(QLatin1String("&#39;"), QLatin1String("'"));
    text.replace(QLatin1String("&nbsp;"), QLatin1String(" "));
    text.replace(QLatin1String("&amp;"), QLatin1String("&"));
    return text.simplified();
}

}  // namespace

QList<CreditSection> parseCredits(const QString& html)
{
    static const QRegularExpression block(QStringLiteral("<h3>(.*?)</h3>|<p>(.*?)</p>"),
                                          QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    QList<CreditSection> sections;
    auto it = block.globalMatch(html);
    while (it.hasNext()) {
        const auto match = it.next();
        if (match.capturedStart(1) >= 0) {
            CreditSection section;
            section.title = plain(match.captured(1));
            sections.append(section);
            continue;
        }
        if (sections.isEmpty())
            continue;
        // "Name <link>": the name is what comes before the angle bracket of the link.
        QString name = plain(match.captured(2));
        const qsizetype link = name.indexOf(QStringLiteral(" <"));
        if (link > 0)
            name = name.left(link).trimmed();
        // Sentences are not people.
        if (name.isEmpty() || name.endsWith(QLatin1Char('!')) || name.startsWith(QStringLiteral("And everyone")))
            continue;
        sections.last().names.append(name);
    }
    sections.removeIf([](const CreditSection& section) { return section.title.isEmpty() || section.names.isEmpty(); });
    return sections;
}

}  // namespace PortalSettings

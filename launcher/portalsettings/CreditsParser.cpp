// SPDX-License-Identifier: GPL-3.0-only
#include "CreditsParser.h"

#include <QRegularExpression>
#include <QTextDocumentFragment>

namespace PortalSettings {

namespace {

QString plain(const QString& html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().simplified();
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
        const QString raw = match.captured(2);
        // "Name <link>": the name is what comes before the first angle bracket of the link.
        QString name = plain(raw);
        const int link = name.indexOf(QStringLiteral(" <"));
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

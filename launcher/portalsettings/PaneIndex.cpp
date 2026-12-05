// SPDX-License-Identifier: GPL-3.0-only
#include "PaneIndex.h"

#include <QRegularExpression>

namespace PortalSettings {

namespace {

// Every "quoted" piece of a line, with \" and \\ read as the characters they stand for.
QStringList literals(const QString& line)
{
    QStringList out;
    QString current;
    bool inside = false;
    for (int i = 0; i < line.size(); i++) {
        const QChar c = line.at(i);
        if (!inside) {
            if (c == QLatin1Char('"')) {
                inside = true;
                current.clear();
            }
            continue;
        }
        if (c == QLatin1Char('\\') && i + 1 < line.size()) {
            current += line.at(++i);
        } else if (c == QLatin1Char('"')) {
            inside = false;
            out.append(current);
        } else {
            current += c;
        }
    }
    return out;
}

}  // namespace

PaneIndex indexPane(const QString& source)
{
    static const QRegularExpression field(QStringLiteral("^\\s*(label|title|description|keywords|caption)\\s*:"));
    static const QRegularExpression oneKey(QStringLiteral("^\\s*(settingKey|key)\\s*:\\s*\"([^\"]+)\""));
    static const QRegularExpression manyKeys(QStringLiteral("^\\s*(settingKeys|keys)\\s*:\\s*\\[([^\\]]*)\\]"));

    PaneIndex index;
    QStringList words;
    // A description written as a choice of sentences goes on over the next lines.
    bool goingOn = false;
    const QStringList lines = source.split(QLatin1Char('\n'));
    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (field.match(line).hasMatch()) {
            words += literals(line);
            goingOn = true;
        } else if (goingOn && (trimmed.startsWith(QLatin1Char('?')) || trimmed.startsWith(QLatin1Char(':')) || trimmed.startsWith(QLatin1Char('+')))) {
            words += literals(line);
        } else {
            goingOn = false;
        }

        if (const auto m = oneKey.match(line); m.hasMatch()) {
            index.keys.append(m.captured(2));
        } else if (const auto many = manyKeys.match(line); many.hasMatch()) {
            index.keys += literals(many.captured(2));
        }
    }
    index.keys.removeDuplicates();
    index.text = words.join(QLatin1Char(' ')).toLower();
    return index;
}

}  // namespace PortalSettings

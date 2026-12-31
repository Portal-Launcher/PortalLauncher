// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncValues.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>

namespace Sync {

namespace {

qsizetype skipDigits(QStringView text, qsizetype pos)
{
    while (pos < text.size() && text.at(pos) >= QLatin1Char('0') && text.at(pos) <= QLatin1Char('9'))
        ++pos;
    return pos;
}

bool isInteger(QStringView text)
{
    const qsizetype start = text.startsWith(QLatin1Char('-')) ? 1 : 0;
    return start < text.size() && skipDigits(text, start) == text.size();
}

// the way Java prints a float or a double: 0.5, -1.0, 1.0E-4
bool isDecimal(QStringView text)
{
    qsizetype pos = text.startsWith(QLatin1Char('-')) ? 1 : 0;
    qsizetype next = skipDigits(text, pos);
    if (next == pos || next == text.size() || text.at(next) != QLatin1Char('.'))
        return false;
    pos = next + 1;
    next = skipDigits(text, pos);
    if (next == pos)
        return false;
    if (next == text.size())
        return true;
    if (text.at(next) != QLatin1Char('E') && text.at(next) != QLatin1Char('e'))
        return false;
    pos = next + 1;
    if (pos < text.size() && (text.at(pos) == QLatin1Char('-') || text.at(pos) == QLatin1Char('+')))
        ++pos;
    next = skipDigits(text, pos);
    return next > pos && next == text.size();
}

bool hasUpperCase(QStringView text)
{
    for (const QChar c : text) {
        if (c.isUpper())
            return true;
    }
    return false;
}

}  // namespace

ValueShape shapeOf(const QString& key, const QString& value)
{
    if (value.isEmpty())
        return ValueShape::Empty;

    if (isKeyBind(key)) {
        // Forge and NeoForge append ":CONTROL" and friends to the bound key
        const qsizetype colon = value.indexOf(QLatin1Char(':'));
        const QStringView base = colon < 0 ? QStringView(value) : QStringView(value).left(colon);
        if (isInteger(base))
            return colon < 0 ? ValueShape::KeyCode : ValueShape::KeyCodeWithModifier;
        if (base.startsWith(QLatin1String("key.")) || base.startsWith(QLatin1String("scancode.")))
            return colon < 0 ? ValueShape::KeyName : ValueShape::KeyNameWithModifier;
        return ValueShape::Word;
    }

    if (value == QLatin1String("true") || value == QLatin1String("false"))
        return ValueShape::Boolean;
    if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
        return ValueShape::QuotedString;
    if (value.startsWith(QLatin1Char('[')) && value.endsWith(QLatin1Char(']')))
        return ValueShape::List;
    if (isInteger(value))
        return ValueShape::Integer;
    if (isDecimal(value))
        return ValueShape::Decimal;
    // 1.11 lower-cased every language code; older games do not find "de_de" and newer ones do not find "de_DE"
    if (key == QLatin1String("lang") && hasUpperCase(value))
        return ValueShape::LegacyLocale;
    return ValueShape::Word;
}

bool shapesCompatible(ValueShape stored, ValueShape current, bool targetWritesKeyModifiers)
{
    if (stored == current)
        return true;

    const auto isWordLike = [](ValueShape shape) { return shape == ValueShape::Word || shape == ValueShape::Empty; };
    if (isWordLike(stored) && isWordLike(current))
        return true;

    // a loader that writes modifiers reads plain binds as "no modifier"
    if (stored == ValueShape::KeyName && current == ValueShape::KeyNameWithModifier)
        return true;
    if (stored == ValueShape::KeyCode && current == ValueShape::KeyCodeWithModifier)
        return true;
    // the other way round needs proof: vanilla and Fabric choke on "key.keyboard.k:CONTROL"
    if (stored == ValueShape::KeyNameWithModifier && current == ValueShape::KeyName)
        return targetWritesKeyModifiers;
    if (stored == ValueShape::KeyCodeWithModifier && current == ValueShape::KeyCode)
        return targetWritesKeyModifiers;

    return false;
}

bool isSwitchWithThirdWord(const QString& key, const QString& stored, const QString& current)
{
    QLatin1String third;
    if (key == QLatin1String("renderClouds"))
        third = QLatin1String("fast");
    else if (key == QLatin1String("oldLighting") || key == QLatin1String("oldHandLight"))
        third = QLatin1String("default");
    else
        return false;
    const auto known = [third](const QString& value) {
        return value == QLatin1String("true") || value == QLatin1String("false") || value == third;
    };
    return known(stored) && known(current);
}

QString shapeText(ValueShape shape)
{
    switch (shape) {
        case ValueShape::Empty:
            return QObject::tr("an empty value");
        case ValueShape::Boolean:
            return QObject::tr("true or false");
        case ValueShape::Integer:
            return QObject::tr("a whole number");
        case ValueShape::Decimal:
            return QObject::tr("a number with decimals");
        case ValueShape::QuotedString:
            return QObject::tr("a quoted text");
        case ValueShape::List:
            return QObject::tr("a list");
        case ValueShape::Word:
            return QObject::tr("a plain word");
        case ValueShape::LegacyLocale:
            return QObject::tr("an old-style language code");
        case ValueShape::KeyName:
            return QObject::tr("a named key");
        case ValueShape::KeyNameWithModifier:
            return QObject::tr("a named key with a modifier");
        case ValueShape::KeyCode:
            return QObject::tr("a numeric key code");
        case ValueShape::KeyCodeWithModifier:
            return QObject::tr("a numeric key code with a modifier");
    }
    return QString();
}

QString unescapeProperty(const QString& raw)
{
    if (!raw.contains(QLatin1Char('\\')))
        return raw;

    QString out;
    out.reserve(raw.size());
    for (qsizetype i = 0; i < raw.size(); ++i) {
        const QChar c = raw.at(i);
        if (c != QLatin1Char('\\') || i + 1 == raw.size()) {
            out.append(c);
            continue;
        }
        const QChar next = raw.at(++i);
        switch (next.unicode()) {
            case 't':
                out.append(QLatin1Char('\t'));
                break;
            case 'n':
                out.append(QLatin1Char('\n'));
                break;
            case 'r':
                out.append(QLatin1Char('\r'));
                break;
            case 'f':
                out.append(QLatin1Char('\f'));
                break;
            case 'u': {
                bool ok = false;
                const ushort code = i + 4 < raw.size() ? raw.mid(i + 1, 4).toUShort(&ok, 16) : ushort(0);
                if (ok) {
                    out.append(QChar(code));
                    i += 4;
                } else {
                    out.append(next);
                }
                break;
            }
            default:
                out.append(next);
        }
    }
    return out;
}

namespace PackList {

namespace {

bool parseEntries(const QString& value, QList<Entry>& entries)
{
    const QString text = value.trimmed();
    if (text.size() < 2 || !text.startsWith(QLatin1Char('[')) || !text.endsWith(QLatin1Char(']')))
        return false;

    const qsizetype end = text.size() - 1;
    qsizetype pos = 1;
    const auto skipSpace = [&] {
        while (pos < end && text.at(pos).isSpace())
            ++pos;
    };

    skipSpace();
    if (pos == end)
        return true;
    for (;;) {
        skipSpace();
        if (pos >= end || text.at(pos) != QLatin1Char('"'))
            return false;
        const qsizetype start = pos++;
        bool closed = false;
        bool escaped = false;
        while (pos < end && !closed) {
            const QChar c = text.at(pos++);
            if (c == QLatin1Char('\\')) {
                escaped = true;
                ++pos;
            } else if (c == QLatin1Char('"')) {
                closed = true;
            }
        }
        if (!closed || pos > end)
            return false;

        Entry entry;
        entry.raw = text.mid(start, pos - start);
        if (escaped) {
            const QJsonDocument decoded = QJsonDocument::fromJson((QLatin1Char('[') + entry.raw + QLatin1Char(']')).toUtf8());
            if (!decoded.isArray() || decoded.array().size() != 1)
                return false;
            entry.id = decoded.array().at(0).toString();
        } else {
            entry.id = entry.raw.mid(1, entry.raw.size() - 2);
        }
        entries.append(entry);

        skipSpace();
        if (pos == end)
            return true;
        if (text.at(pos) != QLatin1Char(','))
            return false;
        ++pos;
    }
}

}  // namespace

bool parse(const QString& value, QList<Entry>& entries)
{
    entries.clear();
    if (parseEntries(value, entries))
        return true;
    entries.clear();  // half a list is worse than none
    return false;
}

bool isBuiltIn(const QString& id)
{
    // "programer_art" is not a typo of ours: older games shipped the pack under that id
    static const QSet<QString> builtIn = {
        QStringLiteral("vanilla"),       QStringLiteral("programmer_art"), QStringLiteral("programer_art"),
        QStringLiteral("high_contrast"), QStringLiteral("fabric"),         QStringLiteral("mod_resources"),
    };
    return builtIn.contains(id);
}

Merged merge(const QString& stored, const QString& current, const QSet<QString>& installed)
{
    Merged merged;
    QList<Entry> wanted;
    QList<Entry> present;
    if (!parse(stored, wanted) || !parse(current, present))
        return merged;
    merged.ok = true;

    QSet<QString> presentIds;
    for (const Entry& entry : present)
        presentIds.insert(entry.id);

    const QLatin1String filePrefix("file/");
    QList<Entry> result;
    QSet<QString> taken;
    for (const Entry& entry : wanted) {
        if (taken.contains(entry.id))
            continue;
        // Packs that mods register ("moonlight:merged_pack") leave nothing in
        // the folder to check for. If the instance already lists one it has
        // it; if not, we cannot know, and leave it out.
        // Up to 1.12 the list holds bare file names, from 1.13 on "file/" comes first.
        const bool available = isBuiltIn(entry.id) || presentIds.contains(entry.id) || installed.contains(entry.id) ||
                               (entry.id.startsWith(filePrefix) && installed.contains(entry.id.mid(filePrefix.size())));
        if (!available) {
            merged.dropped.append(entry.id);
            continue;
        }
        taken.insert(entry.id);
        result.append(entry);
    }
    for (const Entry& entry : present) {
        if (taken.contains(entry.id))
            continue;
        taken.insert(entry.id);
        result.append(entry);
    }

    // same packs, same order: hand back the instance's own text so that a
    // difference in spacing or escaping never shows up as a change
    bool same = result.size() == present.size();
    for (qsizetype i = 0; same && i < result.size(); ++i)
        same = result.at(i).id == present.at(i).id;
    if (same) {
        merged.value = current;
        return merged;
    }

    QStringList tokens;
    tokens.reserve(result.size());
    for (const Entry& entry : result)
        tokens.append(entry.raw);
    merged.value = QLatin1Char('[') + tokens.join(QLatin1Char(',')) + QLatin1Char(']');
    return merged;
}

}  // namespace PackList

}  // namespace Sync

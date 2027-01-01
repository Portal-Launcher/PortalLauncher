// SPDX-License-Identifier: GPL-3.0-only
#include "ConfigFile.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace ModConfig {

namespace {

constexpr QChar kJoin(0x1f);
// Deeper than any mod goes, and far from where the stack ends.
constexpr int kDeepest = 64;

QString words(const char* text)
{
    return QCoreApplication::translate("ModConfig", text);
}

bool isBlank(char c)
{
    return c == ' ' || c == '\t';
}

bool isSpace(char c)
{
    return isBlank(c) || c == '\n' || c == '\r';
}

const QRegularExpression& wholeNumber()
{
    static const QRegularExpression s_it(QStringLiteral("\\A[+-]?[0-9]+\\z"));
    return s_it;
}

const QRegularExpression& decimalNumber()
{
    static const QRegularExpression s_it(QStringLiteral("\\A[+-]?(?:[0-9]+\\.?[0-9]*|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?\\z"));
    return s_it;
}

Kind numberKind(const QString& text)
{
    if (wholeNumber().match(text).hasMatch())
        return Kind::Whole;
    return decimalNumber().match(text).hasMatch() ? Kind::Decimal : Kind::Other;
}

// What an unquoted word is.
Kind plainKind(const QString& text)
{
    return text == QLatin1String("true") || text == QLatin1String("false") ? Kind::Toggle : numberKind(text);
}

std::optional<double> numberIn(QString text)
{
    bool ok = false;
    const double number = QLocale::c().toDouble(text.remove(QLatin1Char('_')).trimmed(), &ok);
    return ok && std::isfinite(number) ? std::optional(number) : std::nullopt;
}

QString unquoted(const QString& text)
{
    if (text.size() > 1 && (text.startsWith(QLatin1Char('"')) || text.startsWith(QLatin1Char('\''))) && text.endsWith(text.at(0)))
        return text.mid(1, text.size() - 2);
    return text;
}

// "a, b" or "[a, b]".
QStringList namesIn(QString text)
{
    text = text.trimmed();
    if (text.startsWith(QLatin1Char('[')) && text.endsWith(QLatin1Char(']')))
        text = text.mid(1, text.size() - 2);
    QStringList out;
    for (const QString& part : text.split(QLatin1Char(','))) {
        const QString name = unquoted(part.trimmed());
        if (name.isEmpty())
            return {};
        out.append(name);
    }
    return out;
}

void takeRange(const QString& said, Value& value)
{
    static const QRegularExpression s_both(QStringLiteral("\\A\\s*(\\S+)\\s*~\\s*(\\S+)\\s*\\z"));
    static const QRegularExpression s_one(QStringLiteral("\\A\\s*([<>])=?\\s*(\\S+)\\s*\\z"));
    if (const auto both = s_both.match(said); both.hasMatch()) {
        value.from = numberIn(both.captured(1));
        value.to = numberIn(both.captured(2));
    } else if (const auto one = s_one.match(said); one.hasMatch()) {
        // Forge writes "> 0" and means that 0 is fine too.
        (one.captured(1) == QLatin1String(">") ? value.from : value.to) = numberIn(one.captured(2));
    }
}

// A default that is none of what the value can be was something else, like the start of a sentence.
bool fitsAsDefault(const Value& value, const QString& text)
{
    switch (value.kind) {
        case Kind::Toggle:
            return text == QLatin1String("true") || text == QLatin1String("false");
        case Kind::Whole:
            return numberKind(text) == Kind::Whole;
        case Kind::Decimal:
            return numberKind(text) != Kind::Other;
        case Kind::Text:
            return !text.contains(QLatin1Char(' ')) && !text.contains(QLatin1Char(','));
        default:
            return false;
    }
}

// Goes through the comment of a value: what a mod's settings library wrote there is taken out and used.
void takeComment(const QStringList& lines, Value& value)
{
    static const QRegularExpression s_line(QStringLiteral("\\A\\s*(range|allowed values|valid values|acceptable values|possible values|default|default value)\\s*[:=]\\s*(.+?)\\s*\\z"),
                                           QRegularExpression::CaseInsensitiveOption);
    // Forge up to 1.12: "How far it goes. [range: 0 ~ 10, default: 5]"
    static const QRegularExpression s_tail(QStringLiteral("\\s*\\[(?:range:\\s*([^,\\]]+?)\\s*(?:,\\s*)?)?(?:default:\\s*(.*?))?\\]\\s*\\z"), QRegularExpression::CaseInsensitiveOption);
    QStringList said;
    const auto choices = [&value](const QString& text) {
        const QStringList names = namesIn(text);
        // "True, False" of a switch says nothing new, and a sentence is no list of choices.
        if (names.size() > 1 && names.size() <= 64 && value.kind == Kind::Text && std::ranges::none_of(names, [](const QString& name) { return name.size() > 60; }))
            value.choices = names;
        return !value.choices.isEmpty();
    };
    for (QString line : lines) {
        if (const auto match = s_line.match(line); match.hasMatch()) {
            const QString what = match.captured(1).toLower();
            if (what == QLatin1String("range")) {
                takeRange(match.captured(2), value);
                if (value.from || value.to)
                    continue;
            } else if (what.startsWith(QLatin1String("default"))) {
                if (const QString text = unquoted(match.captured(2)); fitsAsDefault(value, text)) {
                    value.fallback = text;
                    continue;
                }
            } else if (choices(match.captured(2))) {
                continue;
            }
        } else if (const auto tail = s_tail.match(line); tail.hasMatch() && (tail.capturedLength(1) > 0 || tail.capturedLength(2) > 0)) {
            if (tail.capturedLength(1) > 0)
                takeRange(tail.captured(1), value);
            if (const QString text = unquoted(tail.captured(2)); !text.isEmpty() && fitsAsDefault(value, text))
                value.fallback = text;
            line.truncate(tail.capturedStart());
        }
        // Some mods write a lone dot or a line of dashes where there is nothing to say.
        line = line.trimmed();
        said.append(std::ranges::any_of(line, [](QChar c) { return c.isLetterOrNumber(); }) ? line : QString());
    }
    while (!said.isEmpty() && said.constFirst().isEmpty())
        said.removeFirst();
    while (!said.isEmpty() && said.constLast().isEmpty())
        said.removeLast();
    value.comment = said.join(QLatin1Char('\n'));
    if (value.kind != Kind::Whole && value.kind != Kind::Decimal) {
        value.from.reset();
        value.to.reset();
    } else if (value.from && value.to && *value.from > *value.to) {
        value.from.reset();
        value.to.reset();
    }
    if (value.fallback && !value.choices.isEmpty() && !value.choices.contains(*value.fallback))
        value.fallback.reset();
}

void makeList(Value& value, const QList<Value>& items)
{
    value.kind = Kind::List;
    for (const Value& item : items) {
        if (item.kind == Kind::List || item.kind == Kind::Other || (item.kind != items.constFirst().kind)) {
            value.kind = Kind::Other;
            return;
        }
        value.items.append(item.text);
    }
    if (!items.isEmpty())
        value.itemKind = items.constFirst().kind;
    value.text = value.items.join(QStringLiteral(", "));
}

QByteArray inQuotes(const QString& text, char quote)
{
    QString out{ QChar(QLatin1Char(quote)) };
    for (const QChar c : text) {
        if (c == QLatin1Char('\\') || c == QLatin1Char(quote))
            out += QLatin1Char('\\') + QString(c);
        else if (c == QLatin1Char('\n'))
            out += QLatin1String("\\n");
        else if (c == QLatin1Char('\t'))
            out += QLatin1String("\\t");
        else if (c.unicode() < 0x20 || c.unicode() == 0x7f)
            out += QLatin1String("\\u") + QString::number(c.unicode(), 16).rightJustified(4, QLatin1Char('0'));
        else
            out += c;
    }
    return (out + QLatin1Char(quote)).toUtf8();
}

// The inside of a quoted text whose backslashes mean something, as JSON and TOML agree on them.
QString unescaped(const QByteArray& inside)
{
    if (!inside.contains('\\'))
        return QString::fromUtf8(inside);
    const QString text = QString::fromUtf8(inside);
    QString out;
    for (qsizetype i = 0; i < text.size(); i++) {
        if (text.at(i) != QLatin1Char('\\') || i + 1 >= text.size()) {
            out += text.at(i);
            continue;
        }
        const QChar what = text.at(++i);
        const int digits = what == QLatin1Char('u') ? 4 : what == QLatin1Char('U') ? 8 : what == QLatin1Char('x') ? 2 : 0;
        if (digits > 0) {
            const char32_t code = text.mid(i + 1, digits).toUInt(nullptr, 16);
            out += QString::fromUcs4(&code, 1);
            i += digits;
            continue;
        }
        switch (what.toLatin1()) {
            case 'n': out += QLatin1Char('\n'); break;
            case 't': out += QLatin1Char('\t'); break;
            case 'r': out += QLatin1Char('\r'); break;
            case 'b': out += QLatin1Char('\b'); break;
            case 'f': out += QLatin1Char('\f'); break;
            default: out += what; break;
        }
    }
    return out;
}

// What the four readers have in common.
class Cursor {
   public:
    explicit Cursor(const QByteArray& bytes) : m(bytes) {}

   protected:
    bool over() const { return at >= m.size(); }
    char now() const { return over() ? '\0' : m.at(at); }
    char next() const { return at + 1 < m.size() ? m.at(at + 1) : '\0'; }
    void blanks()
    {
        while (!over() && isBlank(now()))
            at++;
    }
    // The start of this line, when only blanks are in front of `place`; `place` itself otherwise.
    qsizetype lineStart(qsizetype place) const
    {
        qsizetype start = place;
        while (start > 0 && isBlank(m.at(start - 1)))
            start--;
        return start == 0 || m.at(start - 1) == '\n' ? start : place;
    }
    QByteArray restOfLine()
    {
        const qsizetype start = at;
        while (!over() && now() != '\n')
            at++;
        QByteArray line = m.mid(start, at - start);
        if (line.endsWith('\r'))
            line.chop(1);
        return line;
    }
    void skipBom()
    {
        if (m.startsWith("\xEF\xBB\xBF"))
            at = 3;
    }

    const QByteArray& m;
    qsizetype at = 0;
};

}  // namespace

class TomlReader : Cursor {
   public:
    explicit TomlReader(File& file) : Cursor(file.m_bytes), m_file(file) {}

    bool read()
    {
        skipBom();
        m_file.m_sections.insert(QString(), { 0, 0, at, false });
        QStringList comment;
        qsizetype commentStart = -1;
        while (!over()) {
            const qsizetype start = at;
            blanks();
            if (over())
                break;
            if (now() == '\r' || now() == '\n') {
                if (now() == '\r' && next() != '\n')
                    return false;
                at += now() == '\r' ? 2 : 1;
                comment.clear();
                commentStart = -1;
                continue;
            }
            if (now() == '#') {
                at++;
                comment.append(QString::fromUtf8(restOfLine()));
                if (commentStart < 0)
                    commentStart = start;
                at++;
                continue;
            }
            const qsizetype block = commentStart < 0 ? start : commentStart;
            if (now() == '[' ? !header(block) : !entry(block, comment))
                return false;
            comment.clear();
            commentStart = -1;
        }
        return true;
    }

   private:
    std::optional<QString> keyPart()
    {
        if (now() == '"' || now() == '\'') {
            Value text;
            if (!quoted(text) || text.kind != Kind::Text)
                return {};
            return text.text;
        }
        const qsizetype start = at;
        while (!over() && (isalnum(static_cast<unsigned char>(now())) || now() == '_' || now() == '-'))
            at++;
        return at > start ? std::optional(QString::fromLatin1(m.mid(start, at - start))) : std::nullopt;
    }

    std::optional<QStringList> keys()
    {
        QStringList out;
        for (;;) {
            blanks();
            const auto part = keyPart();
            if (!part)
                return {};
            out.append(*part);
            blanks();
            if (now() != '.')
                return out;
            at++;
        }
    }

    // Blanks, maybe a comment, and the end of the line. The comment goes to `said`.
    bool lineEnd(QString* said = nullptr)
    {
        blanks();
        if (now() == '#') {
            at++;
            const QByteArray rest = restOfLine();
            if (said)
                *said = QString::fromUtf8(rest);
        }
        if (now() == '\r' && next() == '\n')
            at++;
        if (!over() && now() != '\n')
            return false;
        if (!over())
            at++;
        return true;
    }

    bool header(qsizetype block)
    {
        at++;
        const bool many = now() == '[';
        if (many)
            at++;
        const auto named = keys();
        if (!named || now() != ']')
            return false;
        at++;
        if (many && now() != ']')
            return false;
        if (many)
            at++;
        if (!lineEnd())
            return false;
        // Under "[[rule]]" everything belongs to the rule before it, and so does "[rule.more]".
        QStringList path;
        for (qsizetype i = 0; i < named->size(); i++) {
            path.append(named->at(i));
            const QString so = path.join(kJoin);
            if (many && i == named->size() - 1)
                path.last() += QStringLiteral("[%1]").arg(m_counts[so]++);
            else if (const int count = m_counts.value(so); count > 0)
                path.last() += QStringLiteral("[%1]").arg(count - 1);
        }
        m_numbered = path != *named;
        m_path = path;
        const QString key = path.join(kJoin);
        if (m_file.m_sections.contains(key))
            return false;
        m_file.m_sections.insert(key, { block, 0, at, false });
        return true;
    }

    bool entry(qsizetype block, QStringList comment)
    {
        const auto named = keys();
        if (!named || now() != '=')
            return false;
        at++;
        blanks();
        Value value;
        value.path = m_path + *named;
        value.depth = static_cast<int>(m_path.size());
        value.numbered = m_numbered;
        value.blockStart = block;
        value.start = at;
        if (!read(value, 0))
            return false;
        value.length = at - value.start;
        QString beside;
        if (!lineEnd(&beside))
            return false;
        if (comment.isEmpty() && !beside.isEmpty())
            comment.append(beside);
        takeComment(comment, value);
        m_file.m_values.append(value);
        m_file.m_sections[m_path.join(kJoin)].insertAt = at;
        return true;
    }

    bool quoted(Value& value)
    {
        const char quote = now();
        const QByteArray three(3, quote);
        if (m.mid(at, 3) == three) {
            // Over several lines: left alone.
            qsizetype end = at + 3;
            for (;; end++) {
                end = m.indexOf(three, end);
                if (end < 0)
                    return false;
                int slashes = 0;
                while (quote == '"' && m.at(end - 1 - slashes) == '\\')
                    slashes++;
                if (slashes % 2 == 0)
                    break;
            }
            at = end + 3;
            while (now() == quote)
                at++;
            value.kind = Kind::Other;
            return true;
        }
        const qsizetype start = ++at;
        while (!over() && now() != quote && now() != '\n')
            at += quote == '"' && now() == '\\' ? 2 : 1;
        if (now() != quote)
            return false;
        const QByteArray inside = m.mid(start, at - start);
        at++;
        value.kind = Kind::Text;
        value.text = quote == '"' ? unescaped(inside) : QString::fromUtf8(inside);
        return true;
    }

    void gap()
    {
        while (!over() && (isSpace(now()) || now() == '#')) {
            if (now() == '#')
                restOfLine();
            else
                at++;
        }
    }

    bool read(Value& value, int deep)
    {
        if (over() || deep > kDeepest)
            return false;
        if (now() == '"' || now() == '\'')
            return quoted(value);
        if (now() == '[') {
            at++;
            QList<Value> items;
            bool noted = false;
            for (;;) {
                const qsizetype before = at;
                gap();
                noted = noted || m.mid(before, at - before).contains('#');
                if (now() == ']')
                    break;
                Value item;
                if (!read(item, deep + 1))
                    return false;
                items.append(item);
                gap();
                if (now() == ',')
                    at++;
                else if (now() != ']')
                    return false;
            }
            at++;
            makeList(value, items);
            // Written anew, the notes between the items would be gone.
            if (noted)
                value.kind = Kind::Other;
            return true;
        }
        if (now() == '{') {
            at++;
            for (;;) {
                gap();
                if (now() == '}')
                    break;
                Value inside;
                if (!keys() || now() != '=')
                    return false;
                at++;
                blanks();
                if (!read(inside, deep + 1))
                    return false;
                gap();
                if (now() == ',')
                    at++;
                else if (now() != '}')
                    return false;
            }
            at++;
            value.kind = Kind::Other;
            return true;
        }
        const qsizetype start = at;
        while (!over() && !isSpace(now()) && now() != ',' && now() != ']' && now() != '}' && now() != '#')
            at++;
        const QString word = QString::fromUtf8(m.mid(start, at - start));
        if (word.isEmpty())
            return false;
        value.text = word;
        value.kind = plainKind(QString(word).remove(QLatin1Char('_')));
        if (value.kind == Kind::Whole || value.kind == Kind::Decimal) {
            value.text.remove(QLatin1Char('_'));
            return true;
        }
        if (value.kind == Kind::Toggle)
            return true;
        // A date, another number system, infinity. Anything else is no TOML.
        static const QRegularExpression s_known(QStringLiteral("\\A(?:[0-9]{2,4}[-:][0-9TZz:.+-]+|0[xob][0-9a-fA-F]+|[+-]?(?:inf|nan))\\z"));
        return s_known.match(word).hasMatch();
    }

    File& m_file;
    QStringList m_path;
    bool m_numbered = false;
    QHash<QString, int> m_counts;
};

class JsonReader : Cursor {
   public:
    explicit JsonReader(File& file) : Cursor(file.m_bytes), m_file(file) {}

    bool read()
    {
        skipBom();
        Notes notes;
        if (!gap(notes) || now() != '{' || !object({}, at, 0))
            return false;
        return gap(notes) && over();
    }

   private:
    struct Notes {
        QStringList lines;
        qsizetype start = -1;
    };

    // Spaces and comments. `sameLine`: only up to the end of this line.
    bool gap(Notes& notes, bool sameLine = false)
    {
        while (!over()) {
            if (isSpace(now())) {
                if (now() == '\n' && sameLine)
                    return true;
                at++;
            } else if (now() == '/' && (next() == '/' || next() == '*')) {
                if (notes.start < 0)
                    notes.start = at;
                if (next() == '/') {
                    at += 2;
                    notes.lines.append(QString::fromUtf8(restOfLine()));
                } else {
                    const qsizetype end = m.indexOf("*/", at + 2);
                    if (end < 0)
                        return false;
                    for (QString line : QString::fromUtf8(m.mid(at + 2, end - at - 2)).split(QLatin1Char('\n'))) {
                        line = line.trimmed();
                        while (line.startsWith(QLatin1Char('*')))
                            line.remove(0, 1);
                        notes.lines.append(line);
                    }
                    at = end + 2;
                }
            } else {
                return true;
            }
        }
        return true;
    }

    bool quoted(QString& out)
    {
        const char quote = now();
        const qsizetype start = ++at;
        while (!over() && now() != quote && now() != '\n')
            at += now() == '\\' ? 2 : 1;
        if (now() != quote)
            return false;
        out = unescaped(m.mid(start, at - start));
        at++;
        return true;
    }

    bool object(const QStringList& path, qsizetype block, int deep)
    {
        if (deep > kDeepest)
            return false;
        at++;
        const QString key = path.join(kJoin);
        File::Section section{ block, 0, at, false };
        Notes notes;
        for (;;) {
            if (!gap(notes))
                return false;
            if (now() == '}')
                break;
            const qsizetype nameStart = at;
            QString name;
            if (now() == '"' || now() == '\'') {
                if (!quoted(name))
                    return false;
            } else {
                while (!over() && (isalnum(static_cast<unsigned char>(now())) || now() == '_' || now() == '$' || now() == '-'))
                    at++;
                name = QString::fromLatin1(m.mid(nameStart, at - nameStart));
                if (name.isEmpty())
                    return false;
            }
            Notes between;
            if (!gap(between) || now() != ':')
                return false;
            at++;
            if (!gap(between))
                return false;
            const qsizetype start = lineStart(notes.start < 0 ? nameStart : notes.start);
            const QStringList full = path + QStringList{ name };
            if (now() == '{') {
                if (m_file.m_sections.contains(full.join(kJoin)) || !object(full, start, deep + 1))
                    return false;
            } else {
                Value value;
                value.path = full;
                value.depth = static_cast<int>(path.size());
                value.blockStart = start;
                value.start = at;
                if (!read(value, deep + 1))
                    return false;
                value.length = at - value.start;
                m_file.m_values.append(value);
            }
            const bool isValue = !m_file.m_values.isEmpty() && m_file.m_values.constLast().path == full;
            section.insertAt = at;
            section.comma = true;
            QStringList above = notes.lines;
            notes = {};
            if (!gap(notes, true))
                return false;
            if (now() == ',') {
                at++;
                section.insertAt = at;
                section.comma = false;
                if (!gap(notes, true))
                    return false;
            }
            // What stands behind a value on its line is about that value.
            if (now() == '\n') {
                if (isValue && above.isEmpty())
                    above = notes.lines;
                notes = {};
            }
            if (isValue)
                takeComment(above, m_file.m_values.last());
            if (section.comma) {
                if (!gap(notes))
                    return false;
                if (now() == ',') {
                    at++;
                    section.insertAt = at;
                    section.comma = false;
                } else if (now() != '}') {
                    return false;
                }
            }
        }
        at++;
        section.end = at;
        m_file.m_sections.insert(key, section);
        return true;
    }

    bool read(Value& value, int deep)
    {
        if (over() || deep > kDeepest)
            return false;
        if (now() == '"' || now() == '\'') {
            value.kind = Kind::Text;
            return quoted(value.text);
        }
        if (now() == '[') {
            at++;
            QList<Value> items;
            bool plain = true;
            for (;;) {
                Notes notes;
                if (!gap(notes))
                    return false;
                plain = plain && notes.start < 0;
                if (now() == ']')
                    break;
                Value item;
                if (now() == '{') {
                    if (!skipObject(deep + 1))
                        return false;
                } else if (!read(item, deep + 1)) {
                    return false;
                }
                items.append(item);
                if (!gap(notes))
                    return false;
                plain = plain && notes.start < 0;
                if (now() == ',')
                    at++;
                else if (now() != ']')
                    return false;
            }
            at++;
            makeList(value, items);
            if (!plain)
                value.kind = Kind::Other;
            return true;
        }
        const qsizetype start = at;
        while (!over() && !isSpace(now()) && !strchr(",]}:/", now()))
            at++;
        value.text = QString::fromUtf8(m.mid(start, at - start));
        value.kind = plainKind(value.text);
        if (value.kind != Kind::Other)
            return true;
        static const QRegularExpression s_known(QStringLiteral("\\A(?:null|[+-]?(?:Infinity|NaN|0[xX][0-9a-fA-F]+))\\z"));
        return s_known.match(value.text).hasMatch();
    }

    // One inside a list: looked through for its end, and for damage.
    bool skipObject(int deep)
    {
        File inside;
        inside.m_bytes = m_file.m_bytes;
        JsonReader reader(inside);
        reader.at = at;
        if (!reader.object({}, at, deep))
            return false;
        at = reader.at;
        return true;
    }

    File& m_file;
};

class ForgeReader : Cursor {
   public:
    explicit ForgeReader(File& file) : Cursor(file.m_bytes), m_file(file) {}

    bool read()
    {
        skipBom();
        m_file.m_sections.insert(QString(), { 0, 0, at, false });
        // Without a single category it is some other kind of .cfg.
        return section({}, 0) && m_file.m_sections.size() > 1;
    }

   private:
    bool section(const QStringList& path, int deep)
    {
        if (deep > kDeepest)
            return false;
        const QString key = path.join(kJoin);
        QStringList comment;
        qsizetype commentStart = -1;
        while (!over()) {
            const qsizetype start = at;
            blanks();
            if (over())
                break;
            if (now() == '\r' || now() == '\n') {
                at++;
                if (m.at(at - 1) == '\n') {
                    comment.clear();
                    commentStart = -1;
                }
                continue;
            }
            if (now() == '#' || now() == '~') {
                at++;
                const QString line = QString::fromUtf8(restOfLine());
                at++;
                if (commentStart < 0)
                    commentStart = start;
                // The frames Forge draws around the name of a category.
                if (line.contains(QLatin1String("####")) || (line.startsWith(QLatin1Char('#')) && line.endsWith(QLatin1Char('#'))) || line.startsWith(QLatin1String("CONFIG_VERSION")))
                    continue;
                comment.append(line);
                continue;
            }
            if (now() == '}') {
                at++;
                return !path.isEmpty();
            }
            const qsizetype block = commentStart < 0 ? start : commentStart;
            const bool typed = next() == ':' && strchr("BIDSC", now());
            const char type = typed ? now() : '\0';
            if (typed)
                at += 2;
            QString name;
            if (now() == '"') {
                const qsizetype end = m.indexOf('"', at + 1);
                if (end < 0)
                    return false;
                name = QString::fromUtf8(m.mid(at + 1, end - at - 1));
                at = end + 1;
            } else {
                const qsizetype from = at;
                while (!over() && !strchr("={<\r\n", now()))
                    at++;
                name = QString::fromUtf8(m.mid(from, at - from)).trimmed();
            }
            blanks();
            if (name.isEmpty())
                return false;
            const QStringList full = path + QStringList{ name };
            if (!typed) {
                if (now() != '{' || m_file.m_sections.contains(full.join(kJoin)))
                    return false;
                at++;
                m_file.m_sections.insert(full.join(kJoin), { block, 0, at, false });
                if (!section(full, deep + 1))
                    return false;
                m_file.m_sections[full.join(kJoin)].end = at;
                m_file.m_sections[key].insertAt = at;
            } else {
                Value value;
                value.path = full;
                value.depth = static_cast<int>(path.size());
                value.blockStart = block;
                if (now() == '=') {
                    at++;
                    value.start = at;
                    const QByteArray line = restOfLine();
                    value.length = line.size();
                    value.text = QString::fromUtf8(line);
                    const QString word = value.text.trimmed();
                    value.kind = type == 'B' ? Kind::Toggle : type == 'I' ? Kind::Whole : type == 'D' ? Kind::Decimal : type == 'S' ? Kind::Text : Kind::Other;
                    if ((type == 'B' && plainKind(word) != Kind::Toggle) || (type == 'I' && numberKind(word) != Kind::Whole) ||
                        (type == 'D' && numberKind(word) == Kind::Other))
                        value.kind = Kind::Other;
                    if (value.kind != Kind::Text)
                        value.text = word;
                } else if (now() == '<') {
                    at++;
                    value.start = at;
                    restOfLine();
                    QList<Value> items;
                    for (;;) {
                        if (over())
                            return false;
                        at++;
                        const qsizetype from = at;
                        const QByteArray line = restOfLine();
                        if (line.trimmed() == ">") {
                            value.length = from - value.start;
                            break;
                        }
                        Value item;
                        item.kind = type == 'S' ? Kind::Text : type == 'B' ? Kind::Toggle : type == 'I' ? Kind::Whole : Kind::Decimal;
                        item.text = QString::fromUtf8(line.trimmed());
                        items.append(item);
                    }
                    value.itemKind = type == 'S' ? Kind::Text : type == 'B' ? Kind::Toggle : type == 'I' ? Kind::Whole : Kind::Decimal;
                    makeList(value, items);
                } else {
                    return false;
                }
                takeComment(comment, value);
                m_file.m_values.append(value);
                m_file.m_sections[key].insertAt = at;
            }
            comment.clear();
            commentStart = -1;
            blanks();
            if (now() == '\r')
                at++;
            if (!over() && now() != '\n' && now() != '}')
                return false;
        }
        return path.isEmpty();
    }

    File& m_file;
};

class PropertiesReader : Cursor {
   public:
    explicit PropertiesReader(File& file) : Cursor(file.m_bytes), m_file(file) {}

    bool read()
    {
        skipBom();
        QStringList comment;
        qsizetype commentStart = -1;
        while (!over()) {
            const qsizetype start = at;
            const QByteArray line = restOfLine();
            at++;
            const QByteArray bare = line.trimmed();
            if (bare.isEmpty()) {
                comment.clear();
                commentStart = -1;
                continue;
            }
            if (bare.startsWith('#') || bare.startsWith('!')) {
                comment.append(QString::fromUtf8(bare.mid(1)));
                if (commentStart < 0)
                    commentStart = start;
                continue;
            }
            // A value that goes on in the next line is rare enough to leave the file to an editor.
            if (bare.endsWith('\\'))
                return false;
            qsizetype split = 0;
            while (split < line.size() && line.at(split) != '=' && line.at(split) != ':')
                split += line.at(split) == '\\' ? 2 : 1;
            // Java takes it for a name with nothing to it. Mostly it is the rest of a comment that lost its sign.
            if (split >= line.size()) {
                if (!comment.isEmpty())
                    comment.append(QString::fromUtf8(bare));
                continue;
            }
            Value value;
            value.path = { unescaped(line.left(split).trimmed()) };
            value.blockStart = commentStart < 0 ? start : commentStart;
            value.start = start + split + 1;
            while (value.start < start + line.size() && isBlank(m.at(value.start)))
                value.start++;
            value.length = start + line.size() - value.start;
            value.text = unescaped(m.mid(value.start, value.length));
            const Kind kind = plainKind(value.text);
            value.kind = kind == Kind::Other ? Kind::Text : kind;
            // Nothing here says what a value is, and 2E3440 is a colour sooner than a number with 3440 zeros.
            if (kind == Kind::Decimal && !value.text.contains(QLatin1Char('.')))
                value.kind = Kind::Text;
            takeComment(comment, value);
            comment.clear();
            commentStart = -1;
            // The last one of a name is the one that counts.
            m_file.m_values.removeIf([&value](const Value& other) { return other.path == value.path; });
            m_file.m_values.append(value);
        }
        m_file.m_sections.insert(QString(), { 0, m.size(), m.size(), false });
        return true;
    }

   private:
    File& m_file;
};

Syntax syntaxOf(const QString& fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QLatin1String("toml"))
        return Syntax::Toml;
    if (suffix == QLatin1String("json") || suffix == QLatin1String("json5") || suffix == QLatin1String("jsonc"))
        return Syntax::Json;
    if (suffix == QLatin1String("properties"))
        return Syntax::Properties;
    return suffix == QLatin1String("cfg") ? Syntax::Forge : Syntax::None;
}

File File::parse(const QByteArray& bytes, Syntax syntax)
{
    File file;
    file.m_bytes = bytes;
    file.m_syntax = syntax;
    // Every place is a place in UTF-8. A file in something else would be written back damaged.
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString all = utf8(bytes);
    Q_UNUSED(all)
    if (!utf8.hasError() && !bytes.contains('\0')) {
        switch (syntax) {
            case Syntax::Toml: file.m_valid = TomlReader(file).read(); break;
            case Syntax::Json: file.m_valid = JsonReader(file).read(); break;
            case Syntax::Forge: file.m_valid = ForgeReader(file).read(); break;
            case Syntax::Properties: file.m_valid = PropertiesReader(file).read(); break;
            case Syntax::None: break;
        }
    }
    if (file.m_valid)
        file.m_valid = file.index();
    if (file.m_valid && syntax == Syntax::Json)
        file.takeRemarks();
    if (!file.m_valid) {
        file.m_values.clear();
        file.m_byKey.clear();
        file.m_sections.clear();
    }
    return file;
}

// The same name twice: nobody can say which one the mod reads.
bool File::index()
{
    for (qsizetype i = 0; i < m_values.size(); i++) {
        const QString key = m_values.at(i).key();
        if (m_byKey.contains(key) || m_sections.contains(key))
            return false;
        m_byKey.insert(key, i);
    }
    return true;
}

// Two ways of writing them are common: "//size" next to "size", and "//" with "//default" next to a "value".
void File::takeRemarks()
{
    for (Value& remark : m_values) {
        const QString name = remark.path.constLast();
        remark.remark = name.startsWith(QLatin1String("//")) || name.startsWith(QLatin1String("_comment")) || name.startsWith(QLatin1String("__comment"));
        const bool beside = name == QLatin1String("comment");
        if (!beside && !name.startsWith(QLatin1String("//")))
            continue;
        QStringList path = remark.path;
        const bool fallback = name == QLatin1String("//default");
        path.last() = fallback || beside || name.size() == 2 ? QStringLiteral("value") : name.mid(2);
        const auto at = m_byKey.constFind(path.join(kJoin));
        if (at == m_byKey.constEnd())
            continue;
        Value& about = m_values[*at];
        remark.remark = true;
        if (!fallback && about.comment.isEmpty())
            about.comment = remark.kind == Kind::List ? remark.items.join(QLatin1Char('\n')) : remark.text;
        else if (fallback && !about.fallback && fitsAsDefault(about, remark.text))
            about.fallback = remark.text;
    }
}

const Value* File::find(const QString& key) const
{
    const auto it = m_byKey.constFind(key);
    return it == m_byKey.constEnd() ? nullptr : &m_values.at(*it);
}

bool File::same(const Value& one, const Value& other)
{
    const auto number = [](Kind kind) { return kind == Kind::Whole || kind == Kind::Decimal; };
    if (number(one.kind) && number(other.kind))
        return one.text == other.text || numberIn(one.text) == numberIn(other.text);
    if (one.kind != other.kind)
        return false;
    return one.kind == Kind::List ? one.items == other.items : one.text == other.text;
}

namespace {

struct Written {
    QByteArray bytes;
    QString problem;
};

QString rangeProblem(const Value& value)
{
    const auto shown = [](double number) { return QLocale().toString(number, 'g', QLocale::FloatingPointShortest); };
    if (value.from && value.to)
        return words(QT_TRANSLATE_NOOP("ModConfig", "This has to be from %1 to %2.")).arg(shown(*value.from), shown(*value.to));
    return value.from ? words(QT_TRANSLATE_NOOP("ModConfig", "It cannot be less than %1.")).arg(shown(*value.from))
                      : words(QT_TRANSLATE_NOOP("ModConfig", "It cannot be more than %1.")).arg(shown(*value.to));
}

// One plain value as this kind of file has it. `as` is the value that was there, for its quotes.
Written written(Syntax syntax, Kind kind, const QString& input, const QByteArray& as)
{
    Written out;
    const QString bare = input.trimmed();
    switch (kind) {
        case Kind::Toggle:
            if (bare != QLatin1String("true") && bare != QLatin1String("false"))
                out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "It can only be true or false."));
            out.bytes = bare.toUtf8();
            return out;
        case Kind::Whole: {
            bool ok = false;
            bare.toLongLong(&ok);
            if (!ok || !wholeNumber().match(bare).hasMatch())
                out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "It has to be a whole number."));
            out.bytes = QByteArray::number(bare.toLongLong());
            return out;
        }
        case Kind::Decimal: {
            QString number = bare;
            number.replace(QLatin1Char(','), QLatin1Char('.'));
            if (!decimalNumber().match(number).hasMatch() || !numberIn(number)) {
                out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "It has to be a number."));
                return out;
            }
            if (number.startsWith(QLatin1Char('+')))
                number.remove(0, 1);
            if (number.startsWith(QLatin1Char('.')))
                number.prepend(QLatin1Char('0'));
            if (number.startsWith(QLatin1String("-.")))
                number.insert(1, QLatin1Char('0'));
            if (number.endsWith(QLatin1Char('.')))
                number += QLatin1Char('0');
            number.replace(QLatin1String(".e"), QLatin1String(".0e"), Qt::CaseInsensitive);
            // "5" in TOML is another kind of number than "5.0", and a mod that asked for the second throws the first away.
            if (wholeNumber().match(number).hasMatch())
                number += QLatin1String(".0");
            out.bytes = number.toLatin1();
            return out;
        }
        case Kind::Text:
            if (syntax == Syntax::Forge) {
                if (input.contains(QLatin1Char('\n')))
                    out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "It has to fit on one line."));
                out.bytes = input.toUtf8();
            } else if (syntax == Syntax::Properties) {
                for (qsizetype i = 0; i < input.size(); i++) {
                    const QChar c = input.at(i);
                    if (c == QLatin1Char('\\') || (i == 0 && c == QLatin1Char(' ')))
                        out.bytes += '\\', out.bytes += c.toLatin1();
                    else if (c == QLatin1Char('\n'))
                        out.bytes += "\\n";
                    else if (c == QLatin1Char('\t'))
                        out.bytes += "\\t";
                    else if (c.unicode() < 0x20 || c.unicode() > 0x7e)
                        // Java reads these files one byte to a letter unless a mod says otherwise. This way is right for both.
                        out.bytes += "\\u" + QByteArray::number(c.unicode(), 16).rightJustified(4, '0');
                    else
                        out.bytes += c.toLatin1();
                }
            } else {
                const char quote = as.startsWith('\'') ? '\'' : '"';
                const bool literal = syntax == Syntax::Toml && quote == '\'';
                const bool simple = std::ranges::none_of(input, [](QChar c) { return c == QLatin1Char('\'') || (c.unicode() < 0x20 && c != QLatin1Char('\t')) || c.unicode() == 0x7f; });
                out.bytes = literal && simple ? '\'' + input.toUtf8() + '\'' : inQuotes(input, literal ? '"' : quote);
            }
            return out;
        case Kind::List:
        case Kind::Other:
            break;
    }
    out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "This one can only be changed in the file itself."));
    return out;
}

// These items the way the list in the file is laid out.
Written writtenItems(const File& file, const Value& value, const QStringList& items);

Written writtenList(const File& file, const Value& value, const QString& input)
{
    Written out;
    // An item with a comma in it could not be told from two.
    if (std::ranges::any_of(value.items, [](const QString& item) { return item.contains(QLatin1Char(',')) || item.contains(QLatin1Char('\n')); })) {
        out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "This one can only be changed in the file itself."));
        return out;
    }
    QStringList items;
    if (!input.trimmed().isEmpty()) {
        for (const QString& item : input.split(QLatin1Char(','))) {
            // One with blanks at its ends keeps them: they do not show, so nobody meant to take them out.
            const auto was = std::ranges::find_if(value.items, [&item](const QString& one) { return one.trimmed() == item.trimmed(); });
            items.append(was == value.items.cend() ? item.trimmed() : *was);
        }
    }
    return writtenItems(file, value, items);
}

Written writtenItems(const File& file, const Value& value, const QStringList& items)
{
    Written out;
    const QByteArray raw = file.rawOf(value);
    const QByteArray quote = raw.contains('"') || !raw.contains('\'') ? "\"" : "'";
    const bool forge = file.syntax() == Syntax::Forge;
    // As it was: each in its own line, or all in one.
    const qsizetype firstLine = raw.indexOf('\n');
    const bool lines = forge || firstLine >= 0;
    const QByteArray end = raw.contains("\r\n") ? "\r\n" : "\n";
    QByteArray in = "    ";
    QByteArray back;
    if (lines) {
        qsizetype i = firstLine + 1;
        while (i < raw.size() && isBlank(raw.at(i)))
            i++;
        if (firstLine >= 0 && i > firstLine + 1 && !value.items.isEmpty())
            in = raw.mid(firstLine + 1, i - firstLine - 1);
        const qsizetype last = raw.lastIndexOf('\n');
        if (!forge)
            back = raw.mid(last + 1, raw.size() - last - 2);
        if (!back.trimmed().isEmpty())
            back.clear();
    }
    QByteArray joined;
    for (qsizetype i = 0; i < items.size(); i++) {
        const Written one = written(file.syntax(), value.itemKind, items.at(i), quote);
        if (!one.problem.isEmpty())
            return one;
        if (forge)
            joined += in + one.bytes + end;
        else if (lines)
            joined += end + in + one.bytes + (i + 1 < items.size() ? "," : "");
        else
            joined += one.bytes + (i + 1 < items.size() ? ", " : "");
    }
    if (forge)
        out.bytes = end + joined;
    else
        out.bytes = '[' + joined + (lines && !items.isEmpty() ? end + back : QByteArray()) + ']';
    return out;
}

}  // namespace

File::Changed File::with(const QString& key, const QString& input) const
{
    Changed out;
    const Value* value = find(key);
    if (!value) {
        out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "This setting is no longer in the file."));
        return out;
    }
    // What is there already is never written anew: [""] and [] look the same in a field.
    if (input == value->text && value->kind != Kind::Other) {
        out.bytes = m_bytes;
        return out;
    }
    const Written made = value->kind == Kind::List ? writtenList(*this, *value, input) : written(m_syntax, value->kind, input, rawOf(*value));
    if (!made.problem.isEmpty()) {
        out.problem = made.problem;
        return out;
    }
    if (value->from || value->to) {
        const double number = numberIn(QString::fromLatin1(made.bytes)).value_or(0);
        if ((value->from && number < *value->from) || (value->to && number > *value->to)) {
            out.problem = rangeProblem(*value);
            return out;
        }
    }
    QByteArray bytes = m_bytes;
    bytes.replace(value->start, value->length, made.bytes);

    const File after = parse(bytes, m_syntax);
    bool right = after.m_valid && after.m_values.size() == m_values.size();
    for (qsizetype i = 0; right && i < m_values.size(); i++) {
        const Value& was = m_values.at(i);
        const Value& is = after.m_values.at(i);
        right = was.path == is.path;
        if (right && was.path != value->path)
            right = rawOf(was) == after.rawOf(is);
        else if (right)
            right = is.kind == was.kind || (was.kind == Kind::List && is.kind == Kind::List) || m_syntax == Syntax::Properties;
    }
    if (!right) {
        out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "This one can only be changed in the file itself."));
        return out;
    }
    out.bytes = bytes;
    return out;
}

// ---- Two people and one file

struct Merging {
    File base;
    File mine;
    File theirs;

    // What was a value is a whole section in the pack's new file.
    bool isSectionNow(const QString& key) const { return theirs.m_sections.contains(key); }

    struct Edit {
        qsizetype at;
        qsizetype length;
        QByteArray bytes;
    };
    QList<Edit> edits;
    // What goes into each section, in the order of the player's file.
    QHash<QString, QList<QByteArray>> added;
    QStringList addedTo;
    // What has to be so afterwards.
    QHash<QString, Value> expected;

    static QString parentOf(const Value& value) { return QStringList(value.path.first(value.depth)).join(kJoin); }

    void addTo(const QString& section, const QByteArray& block)
    {
        if (!added.contains(section))
            addedTo.append(section);
        QList<QByteArray>& blocks = added[section];
        if (!blocks.contains(block))
            blocks.append(block);
    }

    bool numberedAs(const File& one, const File& other) const
    {
        const auto take = [](const File& file) {
            QList<Value> out;
            for (const Value& value : file.values()) {
                if (value.numbered)
                    out.append(value);
            }
            return out;
        };
        const QList<Value> a = take(one);
        const QList<Value> b = take(other);
        return std::ranges::equal(a, b, [](const Value& x, const Value& y) { return x.path == y.path && File::same(x, y); });
    }

    // Takes a value of the player's, or the whole section it is in, over to where the pack's file has no such thing.
    bool takeAlong(const Value& value)
    {
        const QString parent = parentOf(value);
        const bool toml = mine.m_syntax == Syntax::Toml;
        if (toml || theirs.m_sections.contains(parent)) {
            addTo(parent, mine.m_bytes.mid(value.blockStart, value.start + value.length - value.blockStart));
            return true;
        }
        for (int depth = 0; depth < value.depth; depth++) {
            const QStringList path = value.path.first(depth + 1);
            const QString section = path.join(kJoin);
            if (theirs.m_sections.contains(section))
                continue;
            if (theirs.find(section) || !mine.m_sections.contains(section))
                return false;
            const File::Section& whole = mine.m_sections[section];
            addTo(QStringList(path.first(depth)).join(kJoin), mine.m_bytes.mid(whole.blockStart, whole.end - whole.blockStart));
            return true;
        }
        return false;
    }

    std::optional<QByteArray> build()
    {
        const QByteArray end = theirs.m_bytes.contains("\r\n") ? "\r\n" : "\n";
        QByteArray tail;
        const auto asHere = [&end](QByteArray block) {
            block.replace("\r\n", "\n");
            return end == "\n" ? block : block.replace("\n", "\r\n");
        };
        for (const QString& section : std::as_const(addedTo)) {
            const QList<QByteArray>& blocks = added[section];
            if (!theirs.m_sections.contains(section)) {
                // Only TOML comes here: the section goes at the end, where it stands for itself.
                QStringList names;
                for (const QString& part : section.split(kJoin)) {
                    static const QRegularExpression s_bare(QStringLiteral("\\A[A-Za-z0-9_-]+\\z"));
                    names.append(s_bare.match(part).hasMatch() ? part : QString::fromUtf8(inQuotes(part, '"')));
                }
                tail += end + '[' + names.join(QLatin1Char('.')).toUtf8() + ']' + end;
                for (const QByteArray& block : blocks)
                    tail += asHere(block) + end;
                continue;
            }
            const File::Section& place = theirs.m_sections[section];
            QByteArray text;
            if (theirs.m_syntax == Syntax::Toml || theirs.m_syntax == Syntax::Properties) {
                if (place.insertAt > 0 && theirs.m_bytes.at(place.insertAt - 1) != '\n')
                    text += end;
                for (const QByteArray& block : blocks)
                    text += asHere(block) + end;
            } else {
                const bool json = theirs.m_syntax == Syntax::Json;
                for (qsizetype i = 0; i < blocks.size(); i++) {
                    if (json && (i > 0 || place.comma))
                        text += ',';
                    text += end + asHere(blocks.at(i));
                }
                // The closing bracket may be right behind.
                qsizetype next = place.insertAt;
                while (next < theirs.m_bytes.size() && isBlank(theirs.m_bytes.at(next)))
                    next++;
                if (next < theirs.m_bytes.size() && theirs.m_bytes.at(next) == '}')
                    text += end;
            }
            edits.append({ place.insertAt, 0, text });
        }
        std::ranges::stable_sort(edits, [](const Edit& a, const Edit& b) { return a.at > b.at; });
        QByteArray bytes = theirs.m_bytes;
        for (const Edit& edit : std::as_const(edits))
            bytes.replace(edit.at, edit.length, edit.bytes);
        if (!tail.isEmpty())
            bytes += (bytes.endsWith('\n') ? QByteArray() : end) + tail;

        const File after = File::parse(bytes, theirs.m_syntax);
        if (!after.isValid())
            return {};
        for (auto it = expected.constBegin(); it != expected.constEnd(); ++it) {
            const Value* is = after.find(it.key());
            if (!is || !File::same(*is, it.value()))
                return {};
        }
        for (const Value& value : theirs.values()) {
            const Value* is = after.find(value.key());
            if (!is || (!expected.contains(value.key()) && !File::same(*is, value)))
                return {};
        }
        return bytes;
    }
};

namespace {

// Says how the file is written, for the mod that reads it. With the pack's file goes the pack's number: a newer one over
// older values would keep the mod from bringing them up to date.
bool isFormatNumber(const Value& value)
{
    return (value.kind == Kind::Whole || value.kind == Kind::Decimal || value.kind == Kind::Text) &&
           value.path.constLast().endsWith(QLatin1String("version"), Qt::CaseInsensitive);
}

// A list both have changed: the pack's new one, without what the player took out and with what they put in. Only for lists
// that say what belongs to something. In one of numbers, or with the same item twice, the place of an item means something.
std::optional<QStringList> mergedItems(const Value& was, const Value& mine, const Value& comes)
{
    for (const Value* list : { &was, &mine, &comes }) {
        if (list->kind != Kind::List || (!list->items.isEmpty() && list->itemKind != Kind::Text) ||
            QSet<QString>(list->items.begin(), list->items.end()).size() != list->items.size())
            return {};
    }
    // The pack left it alone, or the player only put it in another order.
    if (was.items == comes.items || QSet<QString>(was.items.begin(), was.items.end()) == QSet<QString>(mine.items.begin(), mine.items.end()))
        return {};
    QStringList out = comes.items;
    out.removeIf([&](const QString& item) { return was.items.contains(item) && !mine.items.contains(item); });
    for (qsizetype i = 0; i < mine.items.size(); i++) {
        const QString& item = mine.items.at(i);
        if (was.items.contains(item) || out.contains(item))
            continue;
        // Behind the one it was put behind, if that is still there.
        const qsizetype before = i > 0 ? out.indexOf(mine.items.at(i - 1)) : -1;
        out.insert(before < 0 ? out.size() : before + 1, item);
    }
    return out;
}

}  // namespace

std::optional<Merged> merge(Syntax syntax, const QByteArray& base, const QByteArray& mine, const QByteArray& theirs)
{
    Merging work{ File::parse(base, syntax), File::parse(mine, syntax), File::parse(theirs, syntax), {}, {}, {}, {} };
    if (!work.base.isValid() || !work.mine.isValid() || !work.theirs.isValid())
        return {};
    // Which rule is the third one is anybody's guess once both have changed the list.
    const bool numberedMine = !work.numberedAs(work.base, work.mine);
    if (numberedMine && !work.numberedAs(work.mine, work.theirs))
        return {};

    Merged out;
    for (const Value& value : work.mine.values()) {
        if (value.numbered)
            continue;
        const QString key = value.key();
        const Value* was = work.base.find(key);
        const Value* comes = work.theirs.find(key);
        if (was && File::same(*was, value))
            continue;
        if (comes && (File::same(*comes, value) || isFormatNumber(value)))
            continue;
        if (comes) {
            const bool number = value.kind == Kind::Whole || value.kind == Kind::Decimal;
            const auto it = number ? numberIn(value.text) : std::nullopt;
            const bool fits = (comes->kind == value.kind || (number && comes->kind == Kind::Decimal)) && !(it && comes->from && *it < *comes->from) &&
                              !(it && comes->to && *it > *comes->to) && (comes->choices.isEmpty() || comes->choices.contains(value.text));
            if (!was || !fits) {
                out.given++;
                continue;
            }
            const auto items = mergedItems(*was, value, *comes);
            if (items) {
                if (*items == comes->items)
                    continue;
                Value shape = *comes;
                shape.itemKind = Kind::Text;
                if (const Written list = writtenItems(work.theirs, shape, *items); list.problem.isEmpty()) {
                    work.edits.append({ comes->start, comes->length, list.bytes });
                    shape.items = *items;
                    work.expected.insert(key, shape);
                    out.kept++;
                    continue;
                }
            }
            work.edits.append({ comes->start, comes->length, work.mine.rawOf(value) });
        } else if (work.isSectionNow(key)) {
            out.given++;
            continue;
        } else if (!work.takeAlong(value)) {
            return {};
        }
        work.expected.insert(key, value);
        // What the mod wrote by itself is taken along, and is no doing of the player's as far as anybody can tell.
        if (was)
            out.kept++;
    }
    const auto bytes = work.build();
    if (!bytes)
        return {};
    out.bytes = *bytes;
    return out;
}

QString titleOf(const QString& name)
{
    if (name.contains(QLatin1Char(' ')))
        return name;
    QString out;
    for (qsizetype i = 0; i < name.size(); i++) {
        const QChar c = name.at(i);
        if (c == QLatin1Char('_') || c == QLatin1Char('-') || c == QLatin1Char('.')) {
            if (!out.isEmpty() && !out.endsWith(QLatin1Char(' ')))
                out += QLatin1Char(' ');
            continue;
        }
        const bool big = c.isUpper();
        const bool before = i > 0 && (name.at(i - 1).isLower() || name.at(i - 1).isDigit());
        // "FPSLimit" is "FPS limit".
        const bool after = i > 0 && name.at(i - 1).isUpper() && i + 1 < name.size() && name.at(i + 1).isLower();
        if (big && (before || after) && !out.endsWith(QLatin1Char(' ')))
            out += QLatin1Char(' ');
        const bool alone = (i == 0 || !name.at(i - 1).isUpper()) && (i + 1 >= name.size() || !name.at(i + 1).isUpper());
        out += big && (alone || after) ? c.toLower() : c;
    }
    out = out.trimmed();
    if (out.isEmpty())
        return name;
    out[0] = out.at(0).toUpper();
    return out;
}

namespace {

bool isOnlyValue(const Value& value)
{
    return value.path.size() > 1 && value.path.constLast() == QLatin1String("value");
}

}  // namespace

QString titleOf(const Value& value)
{
    return titleOf(isOnlyValue(value) ? value.path.at(value.path.size() - 2) : value.path.constLast());
}

QStringList sectionsOf(const Value& value)
{
    return value.path.first(value.path.size() - (isOnlyValue(value) ? 2 : 1));
}

}  // namespace ModConfig

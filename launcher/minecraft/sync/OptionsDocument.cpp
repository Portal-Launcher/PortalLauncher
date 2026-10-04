// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/OptionsDocument.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <cstring>

namespace Sync {

namespace {

bool isInlineSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\f';
}

bool hasByteOrderMark(const QByteArray& bytes)
{
    return bytes.size() >= 3 && uchar(bytes[0]) == 0xEF && uchar(bytes[1]) == 0xBB && uchar(bytes[2]) == 0xBF;
}

/**
 * Finds where every leaf value of a JSON object sits in the text. We do not
 * use QJsonDocument for this because writing one back sorts the keys and
 * reflows the whole file, and Sodium's file should come back byte for byte.
 */
class JsonSpans {
   public:
    struct Leaf {
        QString path;
        qsizetype start = 0;
        qsizetype length = 0;
    };

    explicit JsonSpans(const QByteArray& bytes) : m_data(bytes.constData()), m_size(bytes.size()) {}

    bool scan(QList<Leaf>& leaves)
    {
        m_leaves = &leaves;
        m_pos = hasByteOrderMark(QByteArray::fromRawData(m_data, m_size)) ? 3 : 0;
        skipSpace();
        if (!object(QString(), 0, true))
            return false;
        skipSpace();
        return m_pos == m_size;
    }

   private:
    // config files nest two or three levels; this only stops a hostile file from eating the stack
    static constexpr int MaxDepth = 32;

    char peek() const { return m_pos < m_size ? m_data[m_pos] : '\0'; }

    bool eat(char c)
    {
        if (m_pos >= m_size || m_data[m_pos] != c)
            return false;
        ++m_pos;
        return true;
    }

    void skipSpace()
    {
        while (m_pos < m_size && (m_data[m_pos] == ' ' || m_data[m_pos] == '\t' || m_data[m_pos] == '\n' || m_data[m_pos] == '\r'))
            ++m_pos;
    }

    bool object(const QString& path, int depth, bool report)
    {
        if (depth > MaxDepth || !eat('{'))
            return false;
        skipSpace();
        if (eat('}'))
            return true;
        for (;;) {
            skipSpace();
            const qsizetype nameStart = m_pos;
            if (!string())
                return false;
            const QString name = decodeString(nameStart, m_pos - nameStart);
            skipSpace();
            if (!eat(':'))
                return false;
            skipSpace();
            const QString childPath = path.isEmpty() ? name : path + QLatin1Char('.') + name;
            if (peek() == '{') {
                if (!object(childPath, depth + 1, report))
                    return false;
            } else {
                const qsizetype start = m_pos;
                if (!value(depth + 1))
                    return false;
                if (report)
                    m_leaves->append({ childPath, start, m_pos - start });
            }
            skipSpace();
            if (eat(','))
                continue;
            return eat('}');
        }
    }

    bool value(int depth)
    {
        if (depth > MaxDepth)
            return false;
        switch (peek()) {
            case '"':
                return string();
            case '{':
                return object(QString(), depth, false);
            case '[':
                return array(depth);
            case 't':
                return word("true");
            case 'f':
                return word("false");
            case 'n':
                return word("null");
            default:
                return number();
        }
    }

    // a list is one value to us: it is replaced whole or not at all
    bool array(int depth)
    {
        if (!eat('['))
            return false;
        skipSpace();
        if (eat(']'))
            return true;
        for (;;) {
            skipSpace();
            if (!value(depth + 1))
                return false;
            skipSpace();
            if (eat(','))
                continue;
            return eat(']');
        }
    }

    bool string()
    {
        if (!eat('"'))
            return false;
        while (m_pos < m_size) {
            const char c = m_data[m_pos++];
            if (c == '"')
                return true;
            if (c == '\\') {
                if (m_pos >= m_size)
                    return false;
                ++m_pos;
            } else if (uchar(c) < 0x20) {
                return false;
            }
        }
        return false;
    }

    bool digits()
    {
        const qsizetype start = m_pos;
        while (m_pos < m_size && m_data[m_pos] >= '0' && m_data[m_pos] <= '9')
            ++m_pos;
        return m_pos > start;
    }

    bool number()
    {
        eat('-');
        if (!digits())
            return false;
        if (eat('.') && !digits())
            return false;
        if (eat('e') || eat('E')) {
            if (!eat('+'))
                eat('-');
            if (!digits())
                return false;
        }
        return true;
    }

    bool word(const char* text)
    {
        const qsizetype length = qsizetype(std::strlen(text));
        if (m_size - m_pos < length || std::memcmp(m_data + m_pos, text, size_t(length)) != 0)
            return false;
        m_pos += length;
        return true;
    }

    QString decodeString(qsizetype start, qsizetype length) const
    {
        const QByteArray token(m_data + start, length);
        if (!token.contains('\\'))
            return QString::fromUtf8(token.constData() + 1, token.size() - 2);
        return QJsonDocument::fromJson('[' + token + ']').array().at(0).toString();
    }

    const char* m_data;
    qsizetype m_size;
    qsizetype m_pos = 0;
    QList<Leaf>* m_leaves = nullptr;
};

}  // namespace

OptionsDocument OptionsDocument::parse(const QByteArray& bytes, Syntax syntax)
{
    OptionsDocument doc;
    doc.m_bytes = bytes;
    doc.m_syntax = syntax;
    if (syntax == Syntax::Json)
        doc.scanJson();
    else
        doc.scanLines();
    doc.index();
    return doc;
}

bool OptionsDocument::isBlank() const
{
    for (qsizetype i = hasByteOrderMark(m_bytes) ? 3 : 0; i < m_bytes.size(); ++i) {
        const char c = m_bytes[i];
        if (!isInlineSpace(c) && c != '\r' && c != '\n')
            return false;
    }
    return true;
}

QByteArray OptionsDocument::rawValue(const QString& key) const
{
    const auto it = m_last.constFind(key);
    if (it == m_last.constEnd())
        return {};
    const Entry& entry = m_entries.at(*it);
    return m_bytes.mid(entry.start, entry.length);
}

QString OptionsDocument::value(const QString& key) const
{
    const auto it = m_last.constFind(key);
    if (it == m_last.constEnd())
        return {};
    const Entry& entry = m_entries.at(*it);
    // planning reads hundreds of values per instance, so no detour through a copy of the bytes
    return QString::fromUtf8(QByteArrayView(m_bytes).sliced(entry.start, entry.length));
}

bool OptionsDocument::hasValue(const QString& key, const QString& expected) const
{
    const auto it = m_last.constFind(key);
    if (it == m_last.constEnd())
        return false;
    const Entry& entry = m_entries.at(*it);
    const QByteArrayView bytes = QByteArrayView(m_bytes).sliced(entry.start, entry.length);
    if (bytes.size() == expected.size()) {
        // almost every value is plain ASCII, where bytes and characters line up one to one
        qsizetype i = 0;
        while (i < bytes.size() && uchar(bytes[i]) < 0x80 && uchar(bytes[i]) == expected.at(i).unicode())
            ++i;
        if (i == bytes.size())
            return true;
    }
    return QString::fromUtf8(bytes) == expected;
}

bool OptionsDocument::setValue(const QString& key, const QString& value)
{
    const auto it = m_last.constFind(key);
    if (it == m_last.constEnd())
        return false;
    // a line break inside a value would turn one setting into two lines
    if (m_syntax != Syntax::Json && (value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r'))))
        return false;

    const QByteArray replacement = value.toUtf8();
    Entry& entry = m_entries[*it];
    const qsizetype edited = entry.start;
    const qsizetype delta = replacement.size() - entry.length;
    m_bytes.replace(entry.start, entry.length, replacement);
    entry.length = replacement.size();
    if (delta != 0) {
        for (Entry& other : m_entries) {
            if (other.start > edited)
                other.start += delta;
        }
    }
    return true;
}

void OptionsDocument::scanLines()
{
    const char* data = m_bytes.constData();
    const qsizetype size = m_bytes.size();
    qsizetype pos = hasByteOrderMark(m_bytes) ? 3 : 0;
    bool continued = false;
    while (pos < size) {
        qsizetype end = pos;
        while (end < size && data[end] != '\n' && data[end] != '\r')
            ++end;
        if (m_syntax == Syntax::Properties)
            scanPropertiesLine(pos, end, continued);
        else
            scanColonLine(pos, end);
        // Java reads \r\n, \n and a lone \r as line ends, so we do too
        if (end < size && data[end] == '\r')
            ++end;
        if (end < size && data[end] == '\n')
            ++end;
        pos = end;
    }
}

void OptionsDocument::scanColonLine(qsizetype begin, qsizetype end)
{
    if (begin == end)
        return;
    const char* data = m_bytes.constData();
    qsizetype colon = begin;
    while (colon < end && data[colon] != ':')
        ++colon;
    // the game splits at the first colon only; "key:a:b" is key = "a:b"
    if (colon == end || colon == begin) {
        ++m_malformed;
        return;
    }
    m_entries.append({ QString::fromUtf8(data + begin, colon - begin), colon + 1, end - colon - 1 });
}

void OptionsDocument::scanPropertiesLine(qsizetype begin, qsizetype end, bool& continued)
{
    const char* data = m_bytes.constData();

    qsizetype backslashes = 0;
    for (qsizetype i = end; i > begin && data[i - 1] == '\\'; --i)
        ++backslashes;
    const bool continues = (backslashes % 2) == 1;
    const bool tailOfPrevious = continued;
    continued = continues;

    qsizetype pos = begin;
    while (pos < end && isInlineSpace(data[pos]))
        ++pos;
    if (!tailOfPrevious && (pos == end || data[pos] == '#' || data[pos] == '!')) {
        continued = false;
        return;
    }
    // Values folded over several lines are legal but nothing we sync writes
    // them, so such lines are left alone instead of being half understood.
    if (tailOfPrevious || continues) {
        ++m_malformed;
        return;
    }

    qsizetype separator = pos;
    while (separator < end && data[separator] != '=') {
        if (data[separator] == '\\')
            ++separator;
        ++separator;
    }
    qsizetype keyEnd = qMin(separator, end);
    while (keyEnd > pos && isInlineSpace(data[keyEnd - 1]))
        --keyEnd;
    if (separator >= end || keyEnd == pos) {
        ++m_malformed;
        return;
    }
    qsizetype valueStart = separator + 1;
    while (valueStart < end && isInlineSpace(data[valueStart]))
        ++valueStart;
    m_entries.append({ QString::fromUtf8(data + pos, keyEnd - pos), valueStart, end - valueStart });
}

void OptionsDocument::scanJson()
{
    QList<JsonSpans::Leaf> leaves;
    if (!JsonSpans(m_bytes).scan(leaves)) {
        m_valid = false;
        return;
    }
    m_entries.reserve(leaves.size());
    for (const JsonSpans::Leaf& leaf : leaves)
        m_entries.append({ leaf.path, leaf.start, leaf.length });
}

void OptionsDocument::index()
{
    m_last.reserve(m_entries.size());
    for (qsizetype i = 0; i < m_entries.size(); ++i) {
        const QString& key = m_entries.at(i).key;
        if (!m_last.contains(key))
            m_keys.append(key);
        m_last.insert(key, i);
    }
}

}  // namespace Sync

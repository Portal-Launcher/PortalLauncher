// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsMerge.h"

#include <QFileInfo>
#include <QHash>
#include <QList>

#include <algorithm>

namespace SettingsMerge {

namespace {

constexpr qint64 BIGGEST = 256 * 1024;
constexpr int DEEPEST = 64;
// Between the names of a path. No settings file has it.
constexpr char STEP = '\x1f';

struct Value {
    qsizetype at = 0;
    qsizetype size = 0;
    QByteArray group;
    QByteArray line;  // what stands before the value, from its name on
};

// A section, category or object.
struct Group {
    qsizetype end = -1;  // right after its last value, -1 when it has none
    QByteArray indent;
};

struct Doc {
    QByteArray text;
    QHash<QByteArray, Value> values;
    QList<QByteArray> order;
    QHash<QByteArray, Group> groups;
    bool json = false;

    QByteArray raw(const Value& value) const { return text.mid(value.at, value.size); }
    bool add(const QByteArray& path, const Value& value, qsizetype lineAt)
    {
        // Twice the same name: no telling which one counts.
        if (values.contains(path))
            return false;
        values.insert(path, value);
        order.append(path);
        Group& group = groups[value.group];
        group.end = value.at + value.size;
        qsizetype from = lineAt;
        while (from > 0 && (text.at(from - 1) == ' ' || text.at(from - 1) == '\t'))
            from--;
        group.indent = text.mid(from, lineAt - from);
        return true;
    }
};

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// Behind a text in quotes that begins at `at`, or -1.
qsizetype behindQuotes(const QByteArray& text, qsizetype at, bool toml)
{
    const char quote = text.at(at);
    const QByteArray three(3, quote);
    const bool escapes = quote == '"' || !toml;
    if (toml && text.mid(at, 3) == three) {
        for (qsizetype i = at + 3; i < text.size(); i++) {
            if (escapes && text.at(i) == '\\') {
                i++;
            } else if (text.at(i) == quote && text.mid(i, 3) == three) {
                i += 3;
                while (i < text.size() && text.at(i) == quote)
                    i++;
                return i;
            }
        }
        return -1;
    }
    for (qsizetype i = at + 1; i < text.size(); i++) {
        if (escapes && text.at(i) == '\\')
            i++;
        else if (text.at(i) == quote)
            return i + 1;
        else if (text.at(i) == '\n')
            return -1;
    }
    return -1;
}

// Behind a remark that begins at `at`, or `at` itself when none does.
qsizetype behindRemark(const QByteArray& text, qsizetype at, bool toml)
{
    if (text.at(at) != (toml ? '#' : '/'))
        return at;
    if (toml || text.mid(at, 2) == "//") {
        const qsizetype end = text.indexOf('\n', at);
        return end < 0 ? text.size() : end;
    }
    if (text.mid(at, 2) == "/*") {
        const qsizetype end = text.indexOf("*/", at + 2);
        return end < 0 ? text.size() : end + 2;
    }
    return at;
}

// Behind the value that begins at `at`, lists and all, or -1.
qsizetype behindValue(const QByteArray& text, qsizetype at, bool toml)
{
    int depth = 0;
    qsizetype last = at;
    for (qsizetype i = at; i < text.size();) {
        const char c = text.at(i);
        if (c == '"' || c == '\'') {
            i = behindQuotes(text, i, toml);
            if (i < 0)
                return -1;
            last = i;
            if (depth == 0)
                return last;
            continue;
        }
        if (const qsizetype behind = behindRemark(text, i, toml); behind != i) {
            if (depth == 0)
                break;
            i = behind;
            continue;
        }
        if (depth == 0 && (c == '\n' || (!toml && (c == ',' || c == '}' || c == ']'))))
            break;
        if (c == '[' || c == '{')
            depth++;
        if (c == ']' || c == '}') {
            if (--depth < 0)
                return -1;
            if (depth == 0)
                return i + 1;
        }
        i++;
        if (!isSpace(c))
            last = i;
    }
    return depth == 0 && last > at ? last : -1;
}

// The names of "a.'b c'.d", up to `stop`. Moves `at` to it.
bool tomlNames(const QByteArray& text, qsizetype* at, char stop, QList<QByteArray>* names)
{
    bool wants = true;
    for (qsizetype i = *at; i < text.size();) {
        const char c = text.at(i);
        if (c == ' ' || c == '\t') {
            i++;
        } else if (c == stop) {
            *at = i;
            return !wants;
        } else if (c == '.') {
            if (wants)
                return false;
            wants = true;
            i++;
        } else if (!wants) {
            return false;
        } else if (c == '"' || c == '\'') {
            const qsizetype end = behindQuotes(text, i, true);
            if (end < 0)
                return false;
            names->append(text.mid(i + 1, end - i - 2));
            wants = false;
            i = end;
        } else {
            qsizetype end = i;
            while (end < text.size() && !isSpace(text.at(end)) && text.at(end) != '.' && text.at(end) != stop)
                end++;
            if (end == i)
                return false;
            names->append(text.mid(i, end - i));
            wants = false;
            i = end;
        }
    }
    return false;
}

bool readToml(Doc* doc)
{
    const QByteArray& text = doc->text;
    QByteArray section;
    for (qsizetype i = 0; i < text.size();) {
        if (isSpace(text.at(i))) {
            i++;
            continue;
        }
        if (const qsizetype behind = behindRemark(text, i, true); behind != i) {
            i = behind;
            continue;
        }
        if (text.at(i) == '[') {
            // A list of sections. Which one of them is which is anybody's guess.
            if (text.mid(i, 2) == "[[")
                return false;
            i++;
            QList<QByteArray> names;
            if (!tomlNames(text, &i, ']', &names))
                return false;
            section = names.join(STEP);
            i++;
            continue;
        }
        const qsizetype from = i;
        QList<QByteArray> names;
        if (!tomlNames(text, &i, '=', &names))
            return false;
        i++;
        while (i < text.size() && (text.at(i) == ' ' || text.at(i) == '\t'))
            i++;
        const qsizetype end = i < text.size() ? behindValue(text, i, true) : -1;
        if (end < 0)
            return false;
        const QByteArray path = (section.isEmpty() ? QByteArray() : section + STEP) + names.join(STEP);
        if (!doc->add(path, { i, end - i, section, text.mid(from, i - from) }, from))
            return false;
        i = end;
    }
    return true;
}

bool skipJson(const QByteArray& text, qsizetype* at)
{
    while (*at < text.size()) {
        const qsizetype behind = behindRemark(text, *at, false);
        if (behind != *at)
            *at = behind;
        else if (isSpace(text.at(*at)))
            (*at)++;
        else
            return true;
    }
    return false;
}

// `at` is on the opening brace, and then behind the closing one.
bool readObject(Doc* doc, qsizetype* at, const QByteArray& group, int depth)
{
    const QByteArray& text = doc->text;
    if (depth > DEEPEST)
        return false;
    (*at)++;
    while (skipJson(text, at)) {
        if (text.at(*at) == '}') {
            (*at)++;
            return true;
        }
        const qsizetype from = *at;
        QByteArray name;
        if (text.at(from) == '"' || text.at(from) == '\'') {
            *at = behindQuotes(text, from, false);
            if (*at < 0)
                return false;
            name = text.mid(from + 1, *at - from - 2);
        } else {
            while (*at < text.size() && !isSpace(text.at(*at)) && text.at(*at) != ':')
                (*at)++;
            name = text.mid(from, *at - from);
        }
        if (!skipJson(text, at) || text.at(*at) != ':')
            return false;
        (*at)++;
        if (!skipJson(text, at))
            return false;
        const QByteArray path = group.isEmpty() ? name : group + STEP + name;
        const qsizetype value = *at;
        if (text.at(value) == '{') {
            if (!readObject(doc, at, path, depth + 1))
                return false;
            Group& around = doc->groups[group];
            around.end = *at;
        } else {
            const qsizetype end = behindValue(text, value, false);
            if (end < 0 || !doc->add(path, { value, end - value, group, text.mid(from, value - from) }, from))
                return false;
            *at = end;
        }
        if (!skipJson(text, at))
            return false;
        if (text.at(*at) == ',')
            (*at)++;
        else if (text.at(*at) != '}')
            return false;
    }
    return false;
}

bool readJson(Doc* doc)
{
    doc->json = true;
    qsizetype at = 0;
    if (!skipJson(doc->text, &at) || doc->text.at(at) != '{' || !readObject(doc, &at, {}, 0))
        return false;
    return !skipJson(doc->text, &at);
}

// Goes through the lines, each without what is around it.
template <typename Take>
bool eachLine(const QByteArray& text, Take take)
{
    for (qsizetype from = 0; from < text.size();) {
        qsizetype end = text.indexOf('\n', from);
        if (end < 0)
            end = text.size();
        qsizetype a = from;
        qsizetype b = end;
        while (a < b && isSpace(text.at(a)))
            a++;
        while (b > a && isSpace(text.at(b - 1)))
            b--;
        if (a < b && !take(a, b))
            return false;
        from = end + 1;
    }
    return true;
}

bool readLines(Doc* doc)
{
    const QByteArray& text = doc->text;
    QByteArray section;
    return eachLine(text, [&](qsizetype from, qsizetype end) {
        const char first = text.at(from);
        if (first == '#' || first == '!' || first == ';' || text.mid(from, 2) == "//")
            return true;
        if (first == '[' && text.at(end - 1) == ']') {
            section = text.mid(from + 1, end - from - 2);
            return true;
        }
        const QByteArray line = text.mid(from, end - from);
        const qsizetype mark = line.contains('=') ? line.indexOf('=') : line.indexOf(':');
        if (mark <= 0 || line.endsWith('\\'))
            return false;
        qsizetype at = from + mark + 1;
        while (at < end && isSpace(text.at(at)))
            at++;
        const QByteArray name = line.left(mark).trimmed();
        return doc->add(section.isEmpty() ? name : section + STEP + name, { at, end - at, section, text.mid(from, at - from) }, from);
    });
}

bool readForge(Doc* doc)
{
    const QByteArray& text = doc->text;
    QList<QByteArray> inside;
    qsizetype list = -1;
    qsizetype listLine = -1;
    QByteArray listName;
    const auto add = [&](const QByteArray& name, qsizetype lineAt, qsizetype at, qsizetype end) {
        const QByteArray group = inside.join(STEP);
        return doc->add(group.isEmpty() ? name : group + STEP + name, { at, end - at, group, text.mid(lineAt, at - lineAt) }, lineAt);
    };
    const bool good = eachLine(text, [&](qsizetype from, qsizetype end) {
        const QByteArray line = text.mid(from, end - from);
        if (list >= 0) {
            if (line != ">")
                return true;
            const qsizetype at = list;
            list = -1;
            return add(listName, listLine, at, end);
        }
        if (line.startsWith('#') || line.startsWith('~'))
            return true;
        if (line == "}") {
            if (inside.isEmpty())
                return false;
            inside.removeLast();
            return true;
        }
        if (line.endsWith('{')) {
            inside.append(line.chopped(1).trimmed());
            return inside.size() < DEEPEST;
        }
        // S:"a name"=value, or S:name < and a list down to the line that ends it.
        if (line.size() < 4 || line.at(1) != ':')
            return false;
        qsizetype mark = 2;
        if (line.at(2) == '"') {
            mark = line.indexOf('"', 3);
            if (mark < 0)
                return false;
            mark++;
        }
        while (mark < line.size() && line.at(mark) != '=' && line.at(mark) != '<')
            mark++;
        if (mark >= line.size())
            return false;
        const QByteArray name = line.left(mark).trimmed();
        if (line.at(mark) == '=')
            return add(name, from, from + mark + 1, end);
        if (line.endsWith('>'))
            return add(name, from, from + mark, end);
        list = from + mark;
        listLine = from;
        listName = name;
        return true;
    });
    return good && list < 0 && inside.isEmpty();
}

std::optional<Doc> read(const QString& path, const QByteArray& text)
{
    Doc doc;
    doc.text = text;
    const QString suffix = QFileInfo(path).suffix().toLower();
    bool good = false;
    if (suffix == QLatin1String("toml"))
        good = readToml(&doc);
    else if (suffix.startsWith(QLatin1String("json")))
        good = readJson(&doc);
    else if (suffix == QLatin1String("cfg") && text.contains('{'))
        good = readForge(&doc);
    else
        good = readLines(&doc);
    return good ? std::optional(std::move(doc)) : std::nullopt;
}

// The value without what only its looks are made of.
QByteArray plain(const QByteArray& raw, bool toml)
{
    QByteArray out;
    for (qsizetype i = 0; i < raw.size();) {
        const char c = raw.at(i);
        if (c == '"' || c == '\'') {
            const qsizetype end = behindQuotes(raw, i, toml);
            if (end < 0)
                return raw.simplified();
            const QByteArray text = raw.mid(i, end - i);
            const QByteArray words = text.mid(1, text.size() - 2);
            out += words.contains('\\') || words.contains('"') || words.contains('\'') ? text : '"' + words + '"';
            i = end;
            continue;
        }
        if (const qsizetype behind = behindRemark(raw, i, toml); behind != i) {
            i = behind;
            continue;
        }
        if ((c == ']' || c == '}') && out.endsWith(','))
            out.chop(1);
        if (!isSpace(c))
            out += c;
        i++;
    }
    return out;
}

bool same(const QString& path, const QByteArray& one, const QByteArray& other)
{
    if (one == other)
        return true;
    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool toml = suffix == QLatin1String("toml");
    const bool lines = !toml && !suffix.startsWith(QLatin1String("json"));
    const QByteArray a = lines ? one.simplified() : plain(one, toml);
    const QByteArray b = lines ? other.simplified() : plain(other, toml);
    if (a == b)
        return true;
    bool good = false;
    bool alsoGood = false;
    const double x = a.toDouble(&good);
    const double y = b.toDouble(&alsoGood);
    return good && alsoGood && x == y;
}

// Says how the file is written, for the mod that reads it. It belongs to the file around it.
bool isVersion(const QByteArray& path)
{
    const QByteArray name = path.mid(path.lastIndexOf(STEP) + 1).toLower().replace('_', "").replace('-', "");
    return name.endsWith("version");
}

struct Edit {
    qsizetype at = 0;
    qsizetype size = 0;
    QByteArray text;
};

}  // namespace

bool reads(const QString& path, qint64 size)
{
    static const QStringList s_kinds{ QStringLiteral("toml"), QStringLiteral("json"), QStringLiteral("json5"), QStringLiteral("jsonc"),
                                      QStringLiteral("cfg"),  QStringLiteral("ini"),  QStringLiteral("txt"),   QStringLiteral("properties") };
    return size <= BIGGEST && s_kinds.contains(QFileInfo(path).suffix().toLower());
}

std::optional<Merged> merge(const QString& path, const QByteArray& before, const QByteArray& mine, const QByteArray& theirs)
{
    const auto old = read(path, before);
    const auto here = read(path, mine);
    const auto fresh = read(path, theirs);
    if (!old || !here || !fresh)
        return {};

    Merged out;
    QList<Edit> edits;
    QHash<QByteArray, QByteArray> wanted;
    const QByteArray end = theirs.contains("\r\n") ? "\r\n" : "\n";
    for (const QByteArray& name : here->order) {
        const Value& value = here->values[name];
        const QByteArray now = here->raw(value);
        if (isVersion(name) && now != "true" && now != "false")
            continue;
        const auto was = old->values.constFind(name);
        const auto comes = fresh->values.constFind(name);
        if (was != old->values.cend() && same(path, now, old->raw(*was)))
            continue;
        if (comes != fresh->values.cend()) {
            const QByteArray packs = fresh->raw(*comes);
            if (same(path, now, packs))
                continue;
            if (was == old->values.cend() || !same(path, packs, old->raw(*was))) {
                out.whole = false;
                continue;
            }
            edits.append({ comes->at, comes->size, now });
            wanted.insert(name, now);
            continue;
        }
        // The pack had it and has it no more.
        if (was != old->values.cend())
            continue;
        // The pack never had it. The mod wrote it down, and the player may have changed it.
        Group group = fresh->groups.value(value.group);
        if (group.end < 0) {
            out.whole = false;
            continue;
        }
        if (!fresh->json) {
            // Behind a remark on the same line.
            const qsizetype line = theirs.indexOf('\n', group.end);
            group.end = line < 0 ? theirs.size() : line;
            if (group.end > 0 && theirs.at(group.end - 1) == '\r')
                group.end--;
        }
        edits.append({ group.end, 0, (fresh->json ? "," : "") + end + group.indent + value.line + now });
        wanted.insert(name, now);
    }

    std::stable_sort(edits.begin(), edits.end(), [](const Edit& a, const Edit& b) { return a.at < b.at; });
    qsizetype at = 0;
    for (const Edit& edit : std::as_const(edits)) {
        if (edit.at < at)
            return {};
        out.text += theirs.mid(at, edit.at - at) + edit.text;
        at = edit.at + edit.size;
    }
    out.text += theirs.mid(at);

    // Read once more: everything is where it belongs, and nothing else has moved.
    const auto done = read(path, out.text);
    if (!done)
        return {};
    for (auto it = fresh->values.cbegin(); it != fresh->values.cend(); ++it) {
        if (!done->values.contains(it.key()) || (!wanted.contains(it.key()) && done->raw(done->values[it.key()]) != fresh->raw(*it)))
            return {};
    }
    for (auto it = wanted.cbegin(); it != wanted.cend(); ++it) {
        if (!done->values.contains(it.key()) || done->raw(done->values[it.key()]) != *it)
            return {};
    }
    return out;
}

}  // namespace SettingsMerge

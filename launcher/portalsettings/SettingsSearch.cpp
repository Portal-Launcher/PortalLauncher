// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsSearch.h"

#include <QRegularExpression>
#include <QSet>

namespace PortalSettings {

namespace {

// Words that say how a person asks, not what for. "change java" means java,
// "turn off update checks" means update check.
const QSet<QString>& littleWords()
{
    static const QSet<QString> words = {
        QStringLiteral("a"),      QStringLiteral("an"),       QStringLiteral("the"),     QStringLiteral("my"),     QStringLiteral("me"),
        QStringLiteral("i"),      QStringLiteral("to"),       QStringLiteral("of"),      QStringLiteral("for"),    QStringLiteral("in"),
        QStringLiteral("on"),     QStringLiteral("off"),      QStringLiteral("is"),      QStringLiteral("are"),    QStringLiteral("where"),
        QStringLiteral("what"),   QStringLiteral("how"),      QStringLiteral("do"),      QStringLiteral("does"),   QStringLiteral("can"),
        QStringLiteral("change"), QStringLiteral("set"),      QStringLiteral("turn"),    QStringLiteral("make"),   QStringLiteral("switch"),
        QStringLiteral("enable"), QStringLiteral("disable"),  QStringLiteral("use"),     QStringLiteral("want"),   QStringLiteral("more"),
        QStringLiteral("less"),   QStringLiteral("find"),     QStringLiteral("get"),     QStringLiteral("setting"), QStringLiteral("settings"),
        QStringLiteral("option"), QStringLiteral("options"),  QStringLiteral("please"),  QStringLiteral("it"),     QStringLiteral("and"),
        QStringLiteral("or"),     QStringLiteral("with"),     QStringLiteral("at"),      QStringLiteral("be"),     QStringLiteral("give"),
        QStringLiteral("add"),    QStringLiteral("show"),     QStringLiteral("stop"),    QStringLiteral("let"),    QStringLiteral("which"),
    };
    return words;
}

// "checks" to "check", "libraries" to "librar", "downloading" to "download".
// Only ever shorter, so the stem still stands inside the full word in the text.
QString stem(const QString& word)
{
    if (word.size() > 4 && word.endsWith(QLatin1String("ies")))
        return word.left(word.size() - 3);
    if (word.size() > 5 && word.endsWith(QLatin1String("ing")))
        return word.left(word.size() - 3);
    if (word.size() > 3 && word.endsWith(QLatin1Char('s')) && !word.endsWith(QLatin1String("ss")))
        return word.left(word.size() - 1);
    return word;
}

// Every "quoted" piece of a line, with \" and \\ read as the characters they stand for.
// `translated` keeps only the ones inside qsTr(...).
QStringList literals(const QString& line, bool translated)
{
    QStringList out;
    QString current;
    bool inside = false;
    bool wanted = false;
    for (int i = 0; i < line.size(); i++) {
        const QChar c = line.at(i);
        if (!inside) {
            if (c == QLatin1Char('"')) {
                inside = true;
                current.clear();
                wanted = !translated || line.left(i).trimmed().endsWith(QLatin1String("qsTr("));
            }
            continue;
        }
        if (c == QLatin1Char('\\') && i + 1 < line.size()) {
            current += line.at(++i);
        } else if (c == QLatin1Char('"')) {
            inside = false;
            if (wanted)
                out.append(current);
        } else {
            current += c;
        }
    }
    return out;
}

// The qsTr(...) pieces of a line that stand for the whole thing said, leaving out the ones handed to
// .arg() or Format.count() to fill a gap in another: in qsTr("%1 stored once").arg(Format.count(n,
// qsTr("1 file"), qsTr("%1 files"))) only "%1 stored once" says what the row is.
QStringList wholeLiterals(const QString& line)
{
    QStringList out;
    QStringList calls;
    int fillers = 0;
    for (int i = 0; i < line.size(); i++) {
        const QChar c = line.at(i);
        if (c == QLatin1Char('"')) {
            QString current;
            int j = i + 1;
            for (; j < line.size() && line.at(j) != QLatin1Char('"'); j++) {
                if (line.at(j) == QLatin1Char('\\') && j + 1 < line.size())
                    j++;
                current += line.at(j);
            }
            if (fillers == 0 && !calls.isEmpty() && calls.last() == QLatin1String("qsTr"))
                out.append(current);
            i = j;
        } else if (c == QLatin1Char('/') && i + 1 < line.size() && line.at(i + 1) == QLatin1Char('/')) {
            break;
        } else if (c == QLatin1Char('(')) {
            int start = i;
            while (start > 0 && (line.at(start - 1).isLetterOrNumber() || line.at(start - 1) == QLatin1Char('_')))
                start--;
            const QString name = line.mid(start, i - start);
            const bool filler = name == QLatin1String("arg") || name == QLatin1String("count");
            calls.append(filler ? QStringLiteral(".fill") : name);
            if (filler)
                fillers++;
        } else if (c == QLatin1Char(')') && !calls.isEmpty()) {
            if (calls.takeLast() == QLatin1String(".fill"))
                fillers--;
        }
    }
    return out;
}

bool hasGap(const QString& text)
{
    static const QRegularExpression placeholder(QStringLiteral("%\\d"));
    return text.contains(placeholder);
}

// The sentences of a line that read whole without their numbers: "%1 packed into %2. Restore one and
// it returns" keeps only the second sentence, rather than "packed into . Restore one".
QString wholeSentences(const QString& text)
{
    // Chinese and Japanese end theirs with a mark of their own, and no space after it.
    static const QRegularExpression ends(QStringLiteral("(?<=[.!?])\\s+|(?<=[\\x{3002}\\x{FF01}\\x{FF1F}])"));
    QStringList kept;
    for (const QString& sentence : text.split(ends, Qt::SkipEmptyParts)) {
        if (!hasGap(sentence))
            kept.append(sentence.trimmed());
    }
    return kept.join(QLatin1Char(' '));
}

// How many blocks a line opens, less how many it closes, outside quotes and comments.
int braceDelta(const QString& line)
{
    int delta = 0;
    bool inside = false;
    for (int i = 0; i < line.size(); i++) {
        const QChar c = line.at(i);
        if (inside) {
            if (c == QLatin1Char('\\'))
                i++;
            else if (c == QLatin1Char('"'))
                inside = false;
            continue;
        }
        if (c == QLatin1Char('"'))
            inside = true;
        else if (c == QLatin1Char('/') && i + 1 < line.size() && line.at(i + 1) == QLatin1Char('/'))
            break;
        else if (c == QLatin1Char('{'))
            delta++;
        else if (c == QLatin1Char('}'))
            delta--;
    }
    return delta;
}

// A line as `system` reads it: Qt.platform.os === "windows" ? qsTr("one") : qsTr("other") leaves the one it shows.
QString readOn(QString line, const QString& system)
{
    static const QRegularExpression choice(QStringLiteral(
        "Qt\\.platform\\.os === \"(\\w+)\" \\? (qsTr\\(\"(?:[^\"\\\\]|\\\\.)*\"\\)) : (qsTr\\(\"(?:[^\"\\\\]|\\\\.)*\"\\))"));
    for (auto m = choice.match(line); m.hasMatch(); m = choice.match(line))
        line.replace(m.capturedStart(), m.capturedLength(), m.captured(m.captured(1) == system ? 2 : 3));
    return line;
}

// "%1 instances" reads as "instances".
QString plain(QString text)
{
    static const QRegularExpression placeholder(QStringLiteral("%\\d"));
    return text.remove(placeholder).simplified();
}

}  // namespace

QStringList searchWords(const QString& query)
{
    static const QRegularExpression gaps(QStringLiteral("\\s+"));
    static const QRegularExpression edges(QStringLiteral("^[\\p{P}]+|[\\p{P}]+$"));
    QStringList typed;
    for (QString word : query.toLower().split(gaps, Qt::SkipEmptyParts)) {
        word.remove(edges);
        if (!word.isEmpty())
            typed.append(word);
    }
    QStringList out;
    for (const QString& word : typed) {
        if (littleWords().contains(word))
            continue;
        const QString root = stem(word);
        if (!out.contains(root))
            out.append(root);
    }
    if (out.isEmpty()) {
        for (const QString& word : typed) {
            if (!out.contains(word))
                out.append(word);
        }
    }
    return out;
}

bool matchesAll(const QString& text, const QStringList& words)
{
    for (const QString& word : words) {
        if (!text.contains(word))
            return false;
    }
    return true;
}

QString SearchRow::hay() const
{
    return QStringList{ answers, label, description, keywords, group }.join(QLatin1Char(' ')).toLower();
}

QString thisSystem()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("osx");
#else
    return QStringLiteral("linux");
#endif
}

QList<SearchRow> paneRows(const QString& source, const QString& system, const std::function<QString(const QString&)>& translate)
{
    const auto said = [&translate](const QString& text) { return translate ? translate(text) : text; };
    // Translated whole, before anything is cut from it: a part of a text is not in any translation.
    const auto allSaid = [&said](QStringList texts) {
        for (QString& text : texts)
            text = said(text);
        return texts;
    };
    const auto nameRow = [&said](SearchRow& row, const QString& text) {
        row.label = said(text).simplified();
        row.written = row.label == text.simplified() ? QString() : text.simplified();
    };
    static const QRegularExpression onlyOn(QStringLiteral("^\\s*present\\s*:\\s*Qt\\.platform\\.os === \"(\\w+)\"\\s*$"));
    // Where the row asks Portal and not the system, it says so beside it: "present: pane.supported // only on linux windows"
    static const QRegularExpression saysOnlyOn(QStringLiteral("^\\s*present\\s*:.*//\\s*only on ([a-z ]+?)\\s*$"));
    static const QRegularExpression rowStart(QStringLiteral("^\\s*(SettingRow|Settings\\w*Row|InstanceSettingRow)\\s*\\{"));
    static const QRegularExpression groupStart(QStringLiteral("^\\s*SettingsGroup\\s*\\{"));
    static const QRegularExpression field(QStringLiteral("^\\s*(label|searchName|searchNeeds|title|description|keywords|answers|advanced)\\s*:"));
    static const QRegularExpression oneKey(QStringLiteral("^\\s*(settingKey|key)\\s*:\\s*\"([^\"]+)\""));
    static const QRegularExpression manyKeys(QStringLiteral("^\\s*(settingKeys|keys)\\s*:\\s*\\[([^\\]]*)\\]"));

    struct Open {
        enum Kind { Row, Group, Other } kind;
        int depth;
        SearchRow row;
        QString title;
        bool named = false;
        bool elsewhere = false;  // only another system has it
    };

    QList<SearchRow> out;
    QList<Open> open;
    int depth = 0;
    // The field a line that goes on ("? qsTr(...)", ": qsTr(...)") belongs to.
    QString goingOn;

    for (const QString& written : source.split(QLatin1Char('\n'))) {
        const QString line = readOn(written, system);
        const QString trimmed = line.trimmed();
        Open* top = open.isEmpty() ? nullptr : &open.last();
        const bool own = top && depth == top->depth + 1;

        if (own && top->kind != Open::Other) {
            QString name;
            if (const auto m = field.match(line); m.hasMatch()) {
                name = m.captured(1);
                goingOn = name;
            } else if (!goingOn.isEmpty() && (trimmed.startsWith(QLatin1Char('?')) || trimmed.startsWith(QLatin1Char(':')) || trimmed.startsWith(QLatin1Char('+')))) {
                name = goingOn;
            } else {
                goingOn.clear();
            }

            if (top->kind == Open::Group) {
                if (name == QLatin1String("title") && top->title.isEmpty())
                    top->title = plain(said(literals(line, true).value(0)));
            } else if (name == QLatin1String("searchName")) {
                top->named = true;
                nameRow(top->row, literals(line, true).value(0));
            } else if (name == QLatin1String("searchNeeds")) {
                top->row.needs = literals(line, false).value(0);
            } else if (name == QLatin1String("label") && !top->named) {
                // Of a label that reads one way or another, the last is the one at rest. One with a number
                // in it is no name without the number ("files" out of "%1 files"): a row whose every reading
                // has one says what it goes by in searchName.
                for (const QString& found : wholeLiterals(line)) {
                    if (!hasGap(found))
                        nameRow(top->row, found);
                }
            } else if (name == QLatin1String("description")) {
                for (const QString& found : wholeLiterals(line))
                    top->row.description += QLatin1Char(' ') + wholeSentences(said(found));
            } else if (name == QLatin1String("answers")) {
                top->row.answers += QStringLiteral("; ") + allSaid(literals(line, false)).join(QStringLiteral("; "));
            } else if (name == QLatin1String("keywords")) {
                top->row.keywords += QLatin1Char(' ') + allSaid(literals(line, false)).join(QLatin1Char(' '));
            } else if (name == QLatin1String("advanced")) {
                top->row.advanced = trimmed.endsWith(QLatin1String("true"));
            }

            if (top->kind == Open::Row) {
                if (const auto only = onlyOn.match(line); only.hasMatch())
                    top->elsewhere = only.captured(1) != system;
                else if (const auto some = saysOnlyOn.match(line); some.hasMatch())
                    top->elsewhere = !some.captured(1).split(QLatin1Char(' ')).contains(system);
                if (const auto m = oneKey.match(line); m.hasMatch())
                    top->row.keys.append(m.captured(2));
                else if (const auto many = manyKeys.match(line); many.hasMatch())
                    top->row.keys += literals(many.captured(2), false);
            }
        }

        const int delta = braceDelta(line);
        if (delta > 0) {
            Open::Kind kind = rowStart.match(line).hasMatch() ? Open::Row : groupStart.match(line).hasMatch() ? Open::Group : Open::Other;
            open.append(Open{ kind, depth, {}, {} });
            // A line that opens more than one block opens plain ones after the first.
            for (int i = 1; i < delta; i++)
                open.append(Open{ Open::Other, depth + i, {}, {} });
            goingOn.clear();
        }
        depth += delta;
        while (!open.isEmpty() && depth <= open.last().depth) {
            Open done = open.takeLast();
            // A row a list makes (an account, a folder) has no name written out; when it says what it
            // answers, it is known by the first of those.
            if (done.kind == Open::Row && done.row.label.isEmpty())
                done.row.label = done.row.answers.split(QLatin1Char(';'), Qt::SkipEmptyParts).value(0).trimmed();
            if (done.kind == Open::Row && !done.elsewhere && !done.row.label.isEmpty()) {
                for (auto it = open.crbegin(); it != open.crend(); ++it) {
                    if (it->kind == Open::Group) {
                        done.row.group = it->title;
                        break;
                    }
                }
                done.row.description = done.row.description.simplified();
                done.row.keywords = done.row.keywords.simplified();
                done.row.answers = done.row.answers.simplified();
                done.row.keys.removeDuplicates();
                out.append(done.row);
            }
        }
    }
    return out;
}

}  // namespace PortalSettings

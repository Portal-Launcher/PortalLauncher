// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceLogText.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>

#include <algorithm>

#include "GZip.h"
#include "InstanceLog.h"
#include "crashfix/CrashCase.h"
#include "logs/CrashAnalyzer.h"
#include "logs/GameLogText.h"

namespace Portal::LogText {

namespace {

// Only the end of a very long log is worth reading.
constexpr qint64 kWindow = 6 * 1024 * 1024;
// Past this the lines in front are not counted: that alone would take seconds.
constexpr qint64 kCountable = 512LL * 1024 * 1024;

}  // namespace

QStringList hidden(const QStringList& lines, const LogScrub::Known& known)
{
    if (lines.isEmpty())
        return lines;
    // All of them at once is many times quicker than one by one. A console line can itself hold line
    // breaks, so they are kept apart by something a log does not contain.
    static const QString between = QStringLiteral("\n\x1e");
    const QStringList out = LogScrub::hide(lines.join(between), known).split(between);
    if (out.size() == lines.size())
        return out;
    // Something hidden reached over the end of its line ("Authorization:" with the value on the next one).
    QStringList single;
    single.reserve(lines.size());
    for (const QString& line : lines)
        single.append(LogScrub::hide(line, known));
    return single;
}

QString shortened(const QString& line)
{
    if (line.size() <= kMaxLine)
        return line;
    return line.left(kMaxLine) + QCoreApplication::translate("Portal::InstanceLog", " [%1 more characters]").arg(line.size() - kMaxLine);
}

bool isFrame(const QString& line)
{
    static const QRegularExpression frame(QStringLiteral("^\\s+at |^\\s*\\.\\.\\. \\d+ more|^\\s*Caused by: |^\\s*Suppressed: "));
    return frame.match(line).hasMatch();
}

bool isThrown(const QString& line)
{
    static const QRegularExpression thrown(QStringLiteral("^[\\w$.]+(?:Exception|Error)\\b|^Exception in thread "));
    return thrown.match(line).hasMatch();
}

Chunk prepare(const QStringList& lines, const QList<int>& floors, int previous, const LogScrub::Known& known, bool afterFrame)
{
    Chunk out;
    out.text = hidden(lines, known);
    out.levels.reserve(out.text.size());
    out.heads.reserve(out.text.size());
    out.last = previous;
    out.lastFrame = afterFrame;
    for (int i = 0; i < out.text.size(); i++) {
        QString& line = out.text[i];
        line = shortened(line);
        // A frame goes on with what is above it. So does the exception under its message, but one that
        // comes after a trace is the next exception.
        const bool frame = isFrame(line);
        const bool goesOn = out.last >= 1 && (frame || (!out.lastFrame && isThrown(line)));
        if (!goesOn)
            out.last = std::max(InstanceLog::levelOf(line, out.last), i < floors.size() ? floors.at(i) : 0);
        out.lastFrame = goesOn && frame;
        out.levels.append(out.last);
        out.heads.append(!goesOn && out.last > 0);
    }
    return out;
}

Chunk readTail(const QString& path, const LogScrub::Known& known)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    bool cut = false;
    qint64 skipped = 0;
    QByteArray bytes;
    if (path.endsWith(QLatin1String(".gz"))) {
        const QString error = GZip::readGzFileByBlocks(&file, [&bytes, &cut, &skipped](const QByteArray& block) {
            bytes.append(block);
            // Let go in large steps, or every block would move the whole window.
            if (bytes.size() > 2 * kWindow) {
                const auto away = bytes.size() - kWindow;
                skipped += QByteArrayView(bytes).first(away).count('\n');
                bytes = bytes.right(kWindow);
                cut = true;
            }
            return true;
        });
        if (!error.isEmpty())
            return {};
    } else {
        cut = file.size() > kWindow;
        if (cut) {
            const qint64 away = file.size() - kWindow;
            if (away <= kCountable) {
                for (qint64 left = away; left > 0;) {
                    const QByteArray block = file.read(std::min<qint64>(left, 1024 * 1024));
                    if (block.isEmpty())
                        break;
                    skipped += block.count('\n');
                    left -= block.size();
                }
            } else {
                skipped = -1;
            }
            file.seek(away);
        }
        bytes = file.readAll();
    }
    QStringList lines = gameLogText(bytes).split(QLatin1Char('\n'));
    bytes.clear();
    const auto away = [&skipped](qint64 n) {
        if (skipped >= 0)
            skipped += n;
    };
    // The window opened in the middle of a line.
    if (cut && !lines.isEmpty()) {
        lines.removeFirst();
        away(1);
    }
    for (QString& line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
    }
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    if (lines.size() > kMaxLines) {
        const auto over = lines.size() - kMaxLines;
        lines = lines.mid(over);
        away(over);
    }
    Chunk out = prepare(lines, {}, 0, known);
    out.skipped = skipped;
    out.crash = InstanceLog::crashStart(out.levels, out.text);
    return out;
}

QList<Cause> causesIn(const QStringList& lines, const QList<::Runtime::ModFile>& mods)
{
    // What stopped the game is at the end; a log that is all errors is not read twice over for it.
    constexpr qsizetype kEnough = 2 * 1024 * 1024;
    qsizetype first = lines.size();
    qsizetype size = 0;
    while (first > 0 && size < kEnough)
        size += lines.at(--first).size() + 1;
    const QString text = lines.mid(first).join(QLatin1Char('\n'));
    const bool report = text.contains(QLatin1String("---- Minecraft Crash Report ----"));
    if (!report && CrashCase::closedCleanly(text))
        return {};
    const QList<CrashAnalyzer::Finding> findings = CrashAnalyzer::analyze(text, mods);
    if (findings.isEmpty() || (!report && !CrashAnalyzer::endsInError(text) && !CrashAnalyzer::saysWhy(findings.first())))
        return {};
    QList<Cause> out;
    for (const CrashAnalyzer::Finding& finding : findings) {
        if (finding.at < 0 || finding.at >= text.size())
            continue;
        const int line = static_cast<int>(first + QStringView(text).left(finding.at).count(QLatin1Char('\n')));
        // Two readings of the same line are one place to look at.
        if (std::none_of(out.cbegin(), out.cend(), [line](const Cause& one) { return one.line == line; }))
            out.append({ line, finding.title.trimmed() });
    }
    return out;
}

int toDrop(const QStringList& lines, qsizetype chars, int maxLines, qsizetype maxChars)
{
    int drop = 0;
    if (lines.size() > maxLines)
        drop = static_cast<int>(lines.size()) - maxLines + maxLines / 10;
    if (chars > maxChars) {
        qsizetype left = chars;
        for (int i = 0; i < drop; i++)
            left -= lines.at(i).size();
        while (drop < lines.size() - 1 && left > maxChars - maxChars / 10)
            left -= lines.at(drop++).size();
    }
    return drop;
}

}  // namespace Portal::LogText

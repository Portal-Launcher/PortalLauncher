// SPDX-License-Identifier: GPL-3.0-only
#include "GameFiles.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <utility>

#include "SafeNames.h"

namespace GameFiles {

namespace {

constexpr qint64 FullCheckKeepsSeconds = 24 * 60 * 60;
constexpr qint64 TooShortMs = 20 * 1000;
constexpr qint64 ReadAtOnce = 1024 * 1024;
// How many files are named before the rest are counted.
constexpr qsizetype NamedAtMost = 3;

QString tr(const char* text)
{
    return QCoreApplication::translate("GameFiles", text);
}

// A count, said with each language's own plural forms ("%Ln files").
QString tr(const char* text, const char* comment, qsizetype n)
{
    return QCoreApplication::translate("GameFiles", text, comment, static_cast<int>(n));
}

// Empty when the file cannot be read or the check was stopped.
QByteArray sumOf(QFile& file, QCryptographicHash::Algorithm algorithm, const std::function<bool(qint64)>& read)
{
    QCryptographicHash hash(algorithm);
    QByteArray buffer(ReadAtOnce, Qt::Uninitialized);
    while (true) {
        const qint64 got = file.read(buffer.data(), buffer.size());
        if (got < 0)
            return {};
        if (got == 0)
            return hash.result().toHex();
        hash.addData(QByteArrayView(buffer.constData(), got));
        if (!read(got))
            return {};
    }
}

// The sum to hold a file against, the strongest one there is.
std::pair<QString, QCryptographicHash::Algorithm> sumFor(const Wanted& file)
{
    if (!file.sha256.isEmpty())
        return { file.sha256, QCryptographicHash::Sha256 };
    if (!file.sha1.isEmpty())
        return { file.sha1, QCryptographicHash::Sha1 };
    return { file.md5, QCryptographicHash::Md5 };
}

// By the names alone: a folder the player has replaced with a link is still that folder.
bool liesIn(const QDir& folder, const QString& path)
{
    const QString within = folder.relativeFilePath(QFileInfo(path).absoluteFilePath());
    return QDir::isRelativePath(within) && SafeNames::staysWithin(within);
}

}  // namespace

Depth depthFor(bool asked, bool endedBadly, qint64 lastFullCheck, qint64 now)
{
    if (asked)
        return Depth::Full;
    if (!endedBadly)
        return Depth::Quick;
    // A clock set back leaves a check from the future, which says nothing.
    const bool recent = lastFullCheck > 0 && lastFullCheck <= now && now - lastFullCheck < FullCheckKeepsSeconds;
    return recent ? Depth::Quick : Depth::Full;
}

bool endedBadly(bool crashed, int exitCode, qint64 ranForMs)
{
    return crashed || exitCode != 0 || (ranForMs >= 0 && ranForMs < TooShortMs);
}

QList<Finding> check(const QList<Wanted>& files, Depth depth, const Step& step)
{
    // Progress is in bytes when the files are read, and in files when they are only looked at.
    const bool full = depth == Depth::Full;
    qint64 total = 0;
    if (full) {
        for (const Wanted& file : files)
            total += std::max<qint64>(file.size, 1);
    } else {
        total = files.size();
    }

    QList<Finding> out;
    qint64 done = 0;
    for (const Wanted& wanted : files) {
        if (step && !step(done, total))
            return out;
        const qint64 before = done;
        done += full ? std::max<qint64>(wanted.size, 1) : 1;

        const QFileInfo info(wanted.path);
        if (!info.isFile()) {
            out.append({ wanted, Trouble::Missing });
            continue;
        }
        const bool sizeKnown = wanted.size >= 0;
        const bool sizeFits = sizeKnown ? info.size() == wanted.size : info.size() > 0;
        const auto [expected, algorithm] = sumFor(wanted);
        const bool summed = !expected.isEmpty();
        // A publisher's size can be wrong while its sum is right, so the sum has the last word.
        if (sizeFits && (!full || !summed))
            continue;
        if (!sizeFits && (!summed || info.size() == 0)) {
            out.append({ wanted, Trouble::Damaged });
            continue;
        }

        QFile file(wanted.path);
        if (!file.open(QIODevice::ReadOnly)) {
            // Held by another program. The game may well be able to read it later, so it is not called damaged.
            qWarning() << "Could not read" << wanted.path << "to check it:" << file.errorString();
            continue;
        }
        qint64 read = 0;
        bool stopped = false;
        const QByteArray sum = sumOf(file, algorithm, [&](qint64 bytes) {
            read += bytes;
            stopped = full && step && !step(std::min(before + read, done), total);
            return !stopped;
        });
        if (stopped)
            return out;
        if (QString::fromLatin1(sum).compare(expected, Qt::CaseInsensitive) != 0)
            out.append({ wanted, Trouble::Damaged });
    }
    if (step)
        step(total, total);
    return out;
}

QStringList removeDamaged(const QList<Finding>& findings, const QString& folder)
{
    const QDir within(folder);
    QStringList stuck;
    for (const Finding& finding : findings) {
        if (finding.trouble != Trouble::Damaged)
            continue;
        if (!liesIn(within, finding.file.path)) {
            qWarning() << "Left alone, because it is not in" << folder << ":" << finding.file.path;
            stuck.append(finding.file.path);
            continue;
        }
        QFile file(finding.file.path);
        if (!file.remove() && file.exists())
            stuck.append(finding.file.path);
    }
    return stuck;
}

bool keepsFromStarting(const QList<Finding>& findings, qsizetype assetsInAll)
{
    qsizetype assets = 0;
    for (const Finding& finding : findings) {
        if (finding.file.kind != Kind::Asset)
            return true;
        assets++;
    }
    return assets > 0 && assets * 10 >= assetsInAll;
}

QString listed(const QList<Finding>& findings)
{
    QStringList names;
    int assets = 0;
    for (const Finding& finding : findings) {
        if (finding.file.kind == Kind::Asset)
            assets++;
        else if (!names.contains(finding.file.name))
            names.append(finding.file.name);
    }
    const int more = static_cast<int>(std::max<qsizetype>(0, names.size() - NamedAtMost));
    names = names.mid(0, NamedAtMost);
    if (more > 0)
        names.append(tr("%Ln more files", "", more));
    if (assets > 0)
        names.append(tr("%Ln sound and language files", "", assets));
    if (names.size() < 2)
        return names.join(QString());
    const QString last = names.takeLast();
    return tr("%1 and %2").arg(names.join(QStringLiteral(", ")), last);
}

QString offlineReason(const QList<Finding>& findings)
{
    const bool anyMissing = std::any_of(findings.cbegin(), findings.cend(), [](const Finding& f) { return f.trouble == Trouble::Missing; });
    return (anyMissing ? tr("Some game files are not on this PC: %1. Connect to the internet and they are downloaded for you.")
                       : tr("Some game files are damaged: %1. Connect to the internet and they are downloaded again for you."))
        .arg(listed(findings));
}

}  // namespace GameFiles

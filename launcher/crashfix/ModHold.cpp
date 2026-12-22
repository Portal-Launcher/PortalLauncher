// SPDX-License-Identifier: GPL-3.0-only
#include "ModHold.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <optional>

#include "BaseInstance.h"
#include "CrashHunt.h"
#include "KeptFile.h"

namespace ModHold {

namespace {

// Only used from the interface thread.
QSet<QString>& searches()
{
    static QSet<QString> open;
    return open;
}

QString key(const QString& instanceRoot)
{
    return QDir::cleanPath(instanceRoot);
}

// Nothing when it is there and cannot be read: that is not the same as no search.
std::optional<QJsonObject> look(const QString& instanceRoot, int tries)
{
    KeptFile::State state = KeptFile::State::NotRead;
    const auto data = KeptFile::bytesOf(journalOf(instanceRoot), &state, tries);
    if (state == KeptFile::State::Unreadable)
        return {};
    return data ? QJsonDocument::fromJson(*data).object() : QJsonObject();
}

}  // namespace

QString journalOf(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral(".portal-hunt.json"));
}

QJsonObject read(const QString& instanceRoot)
{
    return look(instanceRoot, 5).value_or(QJsonObject());
}

bool write(const QString& instanceRoot, const QJsonObject& journal)
{
    return KeptFile::save(journalOf(instanceRoot), QJsonDocument(journal).toJson(QJsonDocument::Indented)).isEmpty();
}

QStringList offIn(const QJsonObject& journal)
{
    if (!journal.value(QStringLiteral("applied")).toBool())
        return {};
    QStringList files;
    if (journal.contains(QStringLiteral("off"))) {
        for (const QJsonValue& file : journal.value(QStringLiteral("off")).toArray())
            files.append(file.toString());
        return files;
    }
    // Written by Portal 2.2 or older, which did not say which ones: every mod it searched among was on when it began.
    const CrashHunt::State state = CrashHunt::fromJson(journal.value(QStringLiteral("state")).toObject());
    for (const CrashHunt::Mod& mod : state.mods)
        files.append(mod.file);
    return files;
}

bool held(const QString& instanceRoot)
{
    const auto journal = look(instanceRoot, 1);
    return !journal || journal->value(QStringLiteral("applied")).toBool();
}

bool readable(const QString& instanceRoot)
{
    return look(instanceRoot, 5).has_value();
}

namespace {

// By the journal the caller has read: a second look could find it held by another program, and say that nothing is off.
Released putBack(const QString& instanceRoot, const QString& modsDir, QJsonObject journal)
{
    Released out;
    if (!journal.value(QStringLiteral("applied")).toBool())
        return out;
    const QDir dir(modsDir);
    for (const QString& file : offIn(journal)) {
        // A name in the mods folder and nothing else.
        if (file.contains(QLatin1Char('/')) || file.contains(QLatin1Char('\\')) || file.contains(QLatin1Char(':')))
            continue;
        const QString on = dir.filePath(file);
        const QString off = on + QStringLiteral(".disabled");
        // Already on, or gone: nothing to put back.
        if (QFile::exists(on) || !QFile::exists(off))
            continue;
        // The rename the folder model makes when a mod is switched on; nothing is written into the jar.
        if (QFile::rename(off, on))
            out.back++;
        else
            out.stuck.append(file);
    }
    journal.insert(QStringLiteral("applied"), !out.stuck.isEmpty());
    journal.insert(QStringLiteral("off"), QJsonArray::fromStringList(out.stuck));
    if (!write(instanceRoot, journal))
        qWarning() << "What a search for a broken mod had switched off is back, but that could not be written down in" << instanceRoot;
    return out;
}

}  // namespace

Released release(const QString& instanceRoot, const QString& modsDir)
{
    return putBack(instanceRoot, modsDir, read(instanceRoot));
}

bool live(const QString& instanceRoot)
{
    return searches().contains(key(instanceRoot));
}

void setLive(const QString& instanceRoot, bool on)
{
    if (on)
        searches().insert(key(instanceRoot));
    else
        searches().remove(key(instanceRoot));
}

Answer settle(const QString& instanceRoot, const QString& modsDir, bool gameRunning, QStringList* stuck)
{
    if (live(instanceRoot))
        return Answer::Search;
    const auto journal = look(instanceRoot, 5);
    if (!journal)
        return Answer::Unread;
    if (!journal->value(QStringLiteral("applied")).toBool())
        return Answer::Free;
    if (gameRunning)
        return Answer::Busy;
    const Released released = putBack(instanceRoot, modsDir, *journal);
    if (released.back > 0)
        qInfo() << "Put back" << released.back << "mods a search for a broken mod had left switched off in" << instanceRoot;
    if (released.stuck.isEmpty())
        return Answer::Free;
    qWarning() << "Still switched off by a search for a broken mod:" << released.stuck;
    if (stuck)
        *stuck = released.stuck;
    return Answer::Stuck;
}

QString reason(Answer answer, const QStringList& stuck)
{
    switch (answer) {
        case Answer::Free:
            return {};
        case Answer::Search:
            return QCoreApplication::translate("ModHold", "The search for the broken mod is still open and has some mods switched off. Finish or stop it first.");
        case Answer::Busy:
            return QCoreApplication::translate("ModHold", "The search for the broken mod has some mods switched off. Close the game first.");
        case Answer::Unread:
            return QCoreApplication::translate("ModHold", "What a search for a broken mod left to put back could not be read. Close whatever has "
                                                          ".portal-hunt.json open, then try again.");
        case Answer::Stuck:
            return stuck.size() == 1
                       ? QCoreApplication::translate("ModHold", "A search for a broken mod had switched %1 off, and it could not be switched back on. "
                                                                "Close whatever has the file open, then try again.")
                             .arg(stuck.first())
                       : QCoreApplication::translate("ModHold", "A search for a broken mod had switched %1 mods off, and they could not be switched back "
                                                                "on (%2). Close whatever has the files open, then try again.")
                             .arg(stuck.size())
                             .arg(stuck.mid(0, 3).join(QStringLiteral(", ")));
    }
    return {};
}

QString unsettled(const BaseInstance* instance)
{
    QStringList stuck;
    const Answer answer = settle(instance->instanceRoot(), instance->modsRoot(), instance->isRunning(), &stuck);
    return reason(answer, stuck);
}

}  // namespace ModHold

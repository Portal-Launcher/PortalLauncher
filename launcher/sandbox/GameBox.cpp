// SPDX-License-Identifier: GPL-3.0-only
#include "GameBox.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMutex>
#include <QSaveFile>

#include <algorithm>
#include <functional>
#include <utility>

#ifdef Q_OS_WIN
#include "BoxRights.h"

#include <windows.h>
#endif

namespace Sandbox {

namespace {

QString folderOf(const QString& data)
{
    return QDir(data).absoluteFilePath(QStringLiteral("portal/sandbox"));
}

}  // namespace

QString Outcome::words() const
{
    const QString path = QDir::toNativeSeparators(where);
    switch (trouble) {
        case Trouble::None:
        case Trouble::Stopped:
            return {};
        case Trouble::Drive:
            return QCoreApplication::translate("Sandbox", "The sandbox can't work on this drive, because its format doesn't keep files apart: %1").arg(path);
        case Trouble::Folder:
            return QCoreApplication::translate("Sandbox", "The sandbox couldn't open this for the game: %1 (%2)").arg(path, detail);
        case Trouble::Open:
            return QCoreApplication::translate("Sandbox", "The sandbox isn't tight on this PC: games can read %1. Another program may have opened that folder to everyone.").arg(path);
        case Trouble::Shut:
            return QCoreApplication::translate("Sandbox", "The sandbox keeps the game from something it needs: %1").arg(path);
        case Trouble::Agent:
            return QCoreApplication::translate("Sandbox", "The sandbox needs a part of Portal that is missing. Installing Portal again brings it back.");
        case Trouble::System:
            return QCoreApplication::translate("Sandbox", "Windows couldn't make the sandbox. (%1)").arg(detail);
    }
    return {};
}

#ifndef Q_OS_WIN

bool supported()
{
    return false;
}

Outcome GameBox::open()
{
    return { .trouble = Trouble::System };
}

Outcome GameBox::give(const Wish&, const std::atomic_bool&)
{
    return { .trouble = Trouble::System };
}

QString GameBox::ownLibraries() const
{
    return {};
}

int GameBox::tidy(const QString&, const QList<Standing>&, bool, const std::atomic_bool&)
{
    return 0;
}

bool GameBox::hasBoxes(const QString&)
{
    return false;
}

#else

namespace {

// The notes are read, changed and written in one go, by whoever starts a game or tidies up.
QMutex s_noting;

BoxBook readBook(const QString& data)
{
    QFile file(folderOf(data) + QStringLiteral("/boxes.json"));
    return file.open(QIODevice::ReadOnly) ? BoxBook::read(QJsonDocument::fromJson(file.readAll()).object()) : BoxBook();
}

bool writeBook(const QString& data, const BoxBook& book, QString* why = nullptr)
{
    const QString folder = folderOf(data);
    QDir().mkpath(folder);
    QSaveFile file(folder + QStringLiteral("/boxes.json"));
    const bool written = file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(book.write()).toJson()) > 0 && file.commit();
    if (!written && why)
        *why = file.errorString();
    return written;
}

bool note(const QString& data, const std::function<void(BoxBook&)>& change, QString* why = nullptr)
{
    const QMutexLocker lock(&s_noting);
    BoxBook book = readBook(data);
    change(book);
    return writeBook(data, book, why);
}

QString real(const QString& path)
{
    const QString found = QFileInfo(path).canonicalFilePath();
    return found.isEmpty() ? QDir::cleanPath(QFileInfo(path).absoluteFilePath()) : found;
}

// The whole of Java, going by where its program is.
QString javaFolder(const QString& java)
{
    const QFileInfo program(real(java));
    QDir folder = program.absoluteDir();
    if (folder.dirName().compare(QLatin1String("bin"), Qt::CaseInsensitive) == 0 && folder.cdUp()) {
        // Java 8 has a program inside the JDK's own Java, which loads from both.
        if (folder.dirName().compare(QLatin1String("jre"), Qt::CaseInsensitive) == 0 && QFileInfo::exists(folder.absoluteFilePath(QStringLiteral("../bin/javac.exe"))))
            folder.cdUp();
    }
    if (folder.isRoot())
        return {};
    // A java.exe on its own in Downloads, or in a bin folder of the player's, does not make everything around it Java.
    const auto has = [&folder](const char* file) { return QFileInfo::exists(folder.absoluteFilePath(QLatin1String(file))); };
    return has("lib/modules") || has("lib/rt.jar") || has("jre/lib/rt.jar") ? folder.absolutePath() : QString();
}

}  // namespace

bool supported()
{
    return !Rights::sharedSid().isEmpty();
}

QString GameBox::ownLibraries() const
{
    return m_name.isEmpty() ? QString() : folderOf(m_data) + QLatin1Char('/') + m_name + QStringLiteral("/libraries");
}

Outcome GameBox::open()
{
    Outcome out;
    QString why;
    if (!note(m_data, [this](BoxBook& book) { m_name = book.boxFor(m_instance).name; }, &why)) {
        out.trouble = Trouble::System;
        out.detail = why;
        return out;
    }
    m_folder = Rights::makeBox(m_name, &why);
    if (m_folder.isEmpty()) {
        out.trouble = Trouble::System;
        out.detail = why;
        return out;
    }
    for (const QString& folder : { home(), temp(), talk(), home() + QStringLiteral("/AppData/Roaming") }) {
        if (!QDir().mkpath(folder)) {
            out.trouble = Trouble::Folder;
            out.where = folder;
            return out;
        }
    }
    return out;
}

Outcome GameBox::linkLibraries(const QString& from, const std::atomic_bool& stop)
{
    Outcome out;
    const QString to = ownLibraries();
    QDirIterator files(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (files.hasNext() && !stop) {
        const QString file = files.next();
        const QString here = to + file.mid(from.size());
        const QFileInfo there(here);
        if (there.exists() && there.size() == files.fileInfo().size())
            continue;
        QDir().mkpath(there.absolutePath());
        QFile::remove(here);
        // On another drive there is no second name to give.
        if (!CreateHardLinkW(QDir::toNativeSeparators(here).toStdWString().c_str(), QDir::toNativeSeparators(file).toStdWString().c_str(), nullptr) && !QFile::copy(file, here)) {
            out.trouble = Trouble::Folder;
            out.where = here;
            out.detail = qt_error_string();
            return out;
        }
    }
    return out;
}

Outcome GameBox::give(const Wish& wish, const std::atomic_bool& stop)
{
    Outcome out;
    const QByteArray own = Rights::sidOfBox(m_name);
    const QByteArray shared = Rights::sharedSid();
    const Rights::Visitor visitor(m_name);
    if (own.isEmpty() || shared.isEmpty() || !visitor.works()) {
        out.trouble = Trouble::System;
        out.detail = QStringLiteral("token");
        return out;
    }

    const QString game = real(wish.game);
    const QString libraries = real(wish.libraries);
    const QString assets = real(wish.assets);
    const QString skins = assets + QStringLiteral("/skins");
    QDir().mkpath(skins);

    struct Step {
        QString path;
        Rights::Right right;
        bool everybody;
        QStringList except;
    };
    QList<Step> steps;
    const auto covered = [&steps](const QString& path) {
        return std::any_of(steps.cbegin(), steps.cend(), [&path](const Step& step) { return isInside(path, step.path); });
    };
    const auto add = [&](const QString& path, Rights::Right right, bool everybody, const QStringList& except = {}) {
        if (!path.isEmpty() && QFileInfo::exists(path) && !covered(path))
            steps.append({ path, right, everybody, except });
    };

    add(game, Rights::Right::Change, false);
    add(libraries, Rights::Right::Read, true);
    if (QFileInfo::exists(assets)) {
        steps.append({ assets, Rights::Right::Read, true, { skins } });
        steps.append({ skins, Rights::Right::Change, true, {} });
    }
    add(javaFolder(wish.java), Rights::Right::Read, true);
    for (const QString& folder : wish.reads)
        add(real(folder), Rights::Right::Read, false);

    // Forge's first start writes among the libraries.
    if (wish.arguments.contains(QStringLiteral("-Dforgewrapper.librariesDir=") + QDir::toNativeSeparators(ownLibraries()))) {
        out = linkLibraries(libraries, stop);
        if (!out.ok())
            return out;
        add(ownLibraries(), Rights::Right::Change, false);
    }

    Places places = Places::here();
    places.data = m_data;
    places.instance = m_instance;
    places.game = game;
    places.home = m_folder;

    for (const QString& file : filesIn(wish.arguments + wish.classPath)) {
        const Place place = placeOf(file, places);
        if (place != Place::SignIn && place != Place::System)
            add(real(file), Rights::Right::Read, place == Place::Launcher || isInside(file, QCoreApplication::applicationDirPath()));
    }
    for (const QString& path : wish.writes) {
        QFile file(path);
        if (file.exists() || file.open(QIODevice::WriteOnly))
            add(path, Rights::Right::Change, false);
    }
    for (const QString& folder : wish.allowed) {
        // Where it leads today, which need not be where it led when the player chose it.
        if (const QString there = real(folder); mayAllow(there, places))
            add(there, Rights::Right::Change, false);
    }

    for (const QString& path : { game, m_instance }) {
        if (!Rights::driveKeepsRights(path)) {
            out.trouble = Trouble::Drive;
            out.where = path;
            return out;
        }
    }

    BoxBook::Box known;
    QMap<QString, qint64> sharedBefore;
    QList<QByteArray> strangers;
    const auto setDown = [&](const QList<Step>& about) {
        QString why;
        const bool noted = note(m_data, [&](BoxBook& book) {
            BoxBook::Box& box = book.boxFor(m_instance);
            known = box;
            sharedBefore = book.shared;
            strangers.clear();
            for (const BoxBook::Box& other : book.boxes) {
                if (other.name != m_name)
                    strangers.append(Rights::sidOfBox(other.name));
            }
            for (const Step& step : about) {
                QMap<QString, qint64>& given = step.everybody ? book.shared : box.given;
                if (!given.contains(step.path))
                    given.insert(step.path, 0);
            }
        }, &why);
        if (!noted) {
            out.trouble = Trouble::System;
            out.detail = why;
        }
        return noted;
    };
    QStringList links;
    const auto walk = [&](const Step& step) {
        const qint64 since = step.everybody ? sharedBefore.value(step.path) : known.given.value(step.path);
        const Rights::Tally tally = Rights::give(step.path, step.right, step.everybody ? shared : own, step.path == game ? strangers : QList<QByteArray>(), since, stop, step.except);
        out.files += tally.seen;
        out.changed += tally.changed;
        if (step.path == game)
            links = tally.links;
        if (stop) {
            out.trouble = Trouble::Stopped;
            return false;
        }
        if (!tally.failed.isEmpty()) {
            // Programs is open to every box already, and closed to changes by Portal.
            if (step.right == Rights::Right::Read && visitor.canRead(tally.failed))
                return true;
            out.trouble = Trouble::Folder;
            out.where = tally.failed;
            out.detail = qt_error_string(static_cast<int>(tally.error));
            return false;
        }
        note(m_data, [&](BoxBook& book) { (step.everybody ? book.shared : book.boxFor(m_instance).given).insert(step.path, tally.when); });
        return true;
    };

    if (!setDown(steps))
        return out;
    for (const Step& step : std::as_const(steps)) {
        if (!walk(step))
            return out;
    }

    // Links out of the game folder. What was there before the first start was put there by the player, and is taken for part of
    // the instance; a later one may be a mod's.
    QList<Step> more;
    QStringList kept = known.links;
    for (const QString& link : std::as_const(links)) {
        const QString to = QFileInfo(link).canonicalFilePath();
        if (to.isEmpty() || covered(to))
            continue;
        if (!known.known && !kept.contains(link + QLatin1Char('>') + to))
            kept.append(link + QLatin1Char('>') + to);
        const Place place = placeOf(to, places);
        const bool folder = QFileInfo(to).isDir();
        // Where it leads is part of it: a link that was turned is a new one.
        const bool mine = kept.contains(link + QLatin1Char('>') + to) && (place == Place::Elsewhere || place == Place::OtherInstance || place == Place::Launcher) &&
                          (!folder || place != Place::Elsewhere || mayAllow(to, places));
        if (mine && !(folder && isInside(m_data, to)))
            more.append({ to, folder ? Rights::Right::Change : Rights::Right::Read, false, {} });
        else
            out.links.append(link);
    }
    if (!more.isEmpty()) {
        if (!setDown(more))
            return out;
        for (const Step& step : std::as_const(more)) {
            if (!walk(step))
                return out;
        }
    }
    if (!known.known) {
        note(m_data, [&](BoxBook& book) {
            BoxBook::Box& box = book.boxFor(m_instance);
            box.known = true;
            box.links = kept;
        });
    }

    // All of this is worth nothing when it does not hold, so it is tried from the inside.
    for (const QString& secret : wish.secrets) {
        if (visitor.canRead(secret)) {
            out.trouble = Trouble::Open;
            out.where = secret;
            return out;
        }
    }
    for (const QString& needed : { real(wish.java), libraries, assets }) {
        if (QFileInfo::exists(needed) && !visitor.canRead(needed)) {
            out.trouble = Trouble::Shut;
            out.where = needed;
            return out;
        }
    }
    if (!visitor.canWriteIn(game)) {
        out.trouble = Trouble::Shut;
        out.where = game;
    }
    return out;
}

int GameBox::tidy(const QString& data, const QList<Standing>& instances, bool all, const std::atomic_bool& stop)
{
    BoxBook book;
    {
        const QMutexLocker lock(&s_noting);
        book = readBook(data);
    }
    int gone = 0;
    for (const BoxBook::Box& box : std::as_const(book.boxes)) {
        const auto at = std::find_if(instances.cbegin(), instances.cend(), [&box](const Standing& one) { return isInside(one.instance, box.instance) && isInside(box.instance, one.instance); });
        const bool there = at != instances.cend();
        if (!all && there && (at->on || at->running))
            continue;
        // A drive that is not plugged in is not an instance that was deleted.
        if (!all && !there && !QFileInfo::exists(QFileInfo(box.instance).absolutePath()))
            continue;
        bool whole = true;
        for (auto it = box.given.cbegin(); it != box.given.cend(); ++it) {
            if (stop)
                return gone;
            if (QFileInfo::exists(it.key()))
                whole = Rights::take(it.key(), { Rights::sidOfBox(box.name) }, stop).failed.isEmpty() && whole;
        }
        if (stop)
            return gone;
        QDir(folderOf(data) + QLatin1Char('/') + box.name).removeRecursively();
        // What is left of an entry after this names nobody: no other program ever gets this identity.
        Rights::dropBox(box.name);
        if (whole || all || !there) {
            note(data, [&box](BoxBook& now) {
                now.drop(box.name);
                // Files with a second name have the entry every box shares, which goes with the last one.
                for (auto it = box.given.cbegin(); it != box.given.cend(); ++it) {
                    if (QFileInfo::exists(it.key()) && !now.shared.contains(it.key()))
                        now.shared.insert(it.key(), 0);
                }
            });
        }
        gone++;
    }

    bool last = false;
    {
        const QMutexLocker lock(&s_noting);
        book = readBook(data);
        last = book.boxes.isEmpty();
    }
    if (last) {
        for (auto it = book.shared.cbegin(); it != book.shared.cend(); ++it) {
            if (stop)
                return gone;
            if (QFileInfo::exists(it.key()))
                Rights::take(it.key(), { Rights::sharedSid() }, stop);
        }
        const QMutexLocker lock(&s_noting);
        // Nobody started a game in one meanwhile.
        if (!stop && readBook(data).boxes.isEmpty())
            QDir(folderOf(data)).removeRecursively();
    }
    return gone;
}

bool GameBox::hasBoxes(const QString& data)
{
    return QFileInfo::exists(folderOf(data) + QStringLiteral("/boxes.json"));
}

#endif

}  // namespace Sandbox

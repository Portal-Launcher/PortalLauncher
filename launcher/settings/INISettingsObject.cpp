/* Copyright 2013-2021 MultiMC Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "INISettingsObject.h"
#include "FileSystem.h"
#include "SealedStore.h"
#include "SetAside.h"
#include "Setting.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace {
QString entryName(const QString& id)
{
    return QStringLiteral("setting:") + id;
}
}  // namespace

INISettingsObject::INISettingsObject(QStringList paths, QObject* parent) : SettingsObject(parent)
{
    m_filePath = paths.takeFirst();
    m_olderPaths = std::move(paths);
    m_unread = read(m_ini, 5) == INIFile::Load::Unreadable;
    if (m_unread) {
        retryLater();
    } else if (m_ini.wasDamaged()) {
        // A copy of it is kept. Written whole again, or every start would find the same damage and say so.
        QTimer::singleShot(0, this, [this] {
            if (!m_unread && folderIsThere())
                doSave();
        });
    }
}

INISettingsObject::INISettingsObject(QString path, QObject* parent) : INISettingsObject(QStringList{ std::move(path) }, parent) {}

INISettingsObject::~INISettingsObject()
{
    // A write still going on a worker would land after this one and undo it.
    m_writing.waitForFinished();
    if (m_unsaved.isEmpty() || !folderIsThere())
        return;
    // Nobody is told anything here: whoever listened may be half gone. The file may have been changed or exchanged since it
    // was read, so only what is not saved yet goes onto it.
    INIFile last;
    const auto result = read(last, 5);
    if (result == INIFile::Load::Read) {
        const bool first = std::exchange(m_unread, false);
        take(std::move(last));
        if (first)
            settleBeforeSaving();
        last = m_ini;
    } else if (m_retired || (m_unread && result == INIFile::Load::Unreadable)) {
        qWarning() << m_filePath << "could not be read to the end, so these changes are lost:" << m_unsaved.keys();
        return;
    } else {
        last = m_ini;
    }
    if (!last.saveFile(m_filePath))
        qWarning() << m_filePath << "could not be saved to the end. These changes are lost:" << m_unsaved.keys();
}

INIFile::Load INISettingsObject::read(INIFile& into, int tries)
{
    if (!QFile::exists(m_filePath)) {
        const auto older = std::ranges::find_if(m_olderPaths, [](const QString& path) { return QFile::exists(path); });
        if (older != m_olderPaths.end()) {
            // Starting without them would write a new file, and then nobody looks at the older one again.
            if (!FS::copyWhole(*older, m_filePath)) {
                qWarning() << "Could not copy settings from" << *older << "to" << m_filePath;
                return INIFile::Load::Unreadable;
            }
            qDebug() << "Copied settings from" << *older << "to" << m_filePath;
        }
    }
    return into.load(m_filePath, tries);
}

void INISettingsObject::setFilePath(const QString& filePath)
{
    m_filePath = filePath;
}

void INISettingsObject::layOver(INIFile& ini) const
{
    for (const Unsaved& unsaved : m_unsaved) {
        QVariant value;
        for (const QString& key : unsaved.keys) {
            if (ini.contains(key)) {
                value = ini[key];
                break;
            }
        }
        for (const Change& change : unsaved.changes)
            value = change(value);
        for (const QString& key : unsaved.keys)
            ini.remove(key);
        if (value.isValid())
            ini.set(unsaved.keys.first(), value);
    }
}

void INISettingsObject::take(INIFile fresh)
{
    // Of what is sealed, the store has to know what the file has at this moment, and not what is about to be laid over it.
    for (const QString& id : std::as_const(m_sealedIds)) {
        const auto unsaved = m_unsaved.constFind(id);
        if (unsaved == m_unsaved.constEnd())
            continue;
        QByteArray plain;
        for (const QString& key : unsaved->keys) {
            if (fresh.contains(key)) {
                plain = fresh.value(key).toString().toUtf8();
                break;
            }
        }
        m_leaving.insert(id, plain);
    }
    layOver(fresh);
    m_ini = std::move(fresh);
}

bool INISettingsObject::reload()
{
    INIFile fresh;
    const auto result = read(fresh, 5);
    if (result == INIFile::Load::Unreadable) {
        // What was read earlier is still good to go on with, and can be saved again.
        return !m_unread;
    }
    if (result == INIFile::Load::Missing)
        return false;
    const auto before = values();
    take(std::move(fresh));
    const bool first = std::exchange(m_unread, false);
    announceChanges(before);
    if (first)
        emit readAgain();
    return true;
}

bool INISettingsObject::tryToRead()
{
    INIFile fresh;
    if (read(fresh, 1) == INIFile::Load::Unreadable)
        return false;
    qInfo() << m_filePath << "can be read again.";
    const auto before = values();
    take(std::move(fresh));
    m_unread = false;
    // Before anybody hears of it: whoever changes something then saves all of it.
    settleBeforeSaving();
    announceChanges(before);
    emit readAgain();
    return true;
}

bool INISettingsObject::folderIsThere() const
{
    // Saving makes the folder too, and one that was deleted meanwhile must not come back with nothing else in it.
    return QFileInfo(QFileInfo(m_filePath).absolutePath()).isDir();
}

// A second, then longer, never more than a minute.
void INISettingsObject::retryLater()
{
    if (m_retired)
        return;
    if (!m_retry) {
        m_retry = new QTimer(this);
        m_retry->setSingleShot(true);
        connect(m_retry, &QTimer::timeout, this, [this] {
            if (m_unread && !tryToRead()) {
                SetAside::waiting(m_filePath, tr("Another program may have it open. Portal keeps trying, and what you change waits until then."));
                retryLater();
                return;
            }
            if (!m_unsaved.isEmpty() && folderIsThere())
                doSave();
        });
    }
    // Changes that come in while it waits do not push it further away.
    if (m_retry->isActive())
        return;
    m_failures++;
    m_retry->start(std::min(60000, 1000 << std::min(m_failures - 1, 6)));
}

void INISettingsObject::suspendSave()
{
    m_holds++;
}

void INISettingsObject::resumeSave()
{
    Q_ASSERT(m_holds > 0);
    if (--m_holds == 0 && m_doSave) {
        doSave();
    }
}

void INISettingsObject::setInBackground(const QString& id, const QVariant& value)
{
    // Somebody holds the saves already, or there is nothing to save onto yet; the value goes out with theirs.
    if (m_holds > 0 || m_unread) {
        set(id, value);
        return;
    }
    m_holds++;
    set(id, value);
    m_doSave = false;
    m_writing = QtConcurrent::run([ini = m_ini, path = m_filePath]() mutable { return ini.saveFile(path); });
    m_writing.then(this, [this](bool saved) {
        // Whatever changed since goes out now, and so does this when it did not work.
        if (saved && !m_doSave) {
            m_unsaved.clear();
            m_leaving.clear();
        }
        m_doSave = m_doSave || !saved;
        resumeSave();
    });
}

void INISettingsObject::update(const QString& id, const Change& change)
{
    m_change = change;
    set(id, change(get(id)));
    m_change = {};
}

void INISettingsObject::remember(const Setting& setting, const QVariant& value)
{
    Unsaved& unsaved = m_unsaved[setting.id()];
    unsaved.keys = setting.configKeys();
    if (m_change) {
        unsaved.changes.append(m_change);
    } else {
        unsaved.changes = { [value](const QVariant&) { return value; } };
    }
}

void INISettingsObject::setSealed(SealedStore* store, const QStringList& ids)
{
    m_sealed = store;
    m_sealedIds = ids;
    // What was entered while the file could not be read went into the file with the rest.
    connect(this, &SettingsObject::readAgain, this, [this] {
        if (m_settled)
            settleSealed();
    }, Qt::QueuedConnection);
}

QVariant INISettingsObject::plainValue(const Setting& setting) const
{
    for (const QString& key : setting.configKeys()) {
        if (m_ini.contains(key))
            return m_ini.value(key);
    }
    return {};
}

QByteArray INISettingsObject::plainOnDisk(const Setting& setting) const
{
    const auto leaving = m_leaving.constFind(setting.id());
    return leaving != m_leaving.constEnd() ? *leaving : plainValue(setting).toString().toUtf8();
}

bool INISettingsObject::seal(const Setting& setting, const QString& value)
{
    const QString name = entryName(setting.id());
    const SealedStore::State state = m_sealed->find(name).state;
    // What the file has for it is not known, and the store has to know which one it replaces.
    if (m_unread)
        return false;
    if (value.isEmpty()) {
        // One that cannot be opened reads as empty too: a page that writes back what it shows must not take it away.
        if (state == SealedStore::State::Open)
            m_sealed->forget({ name });
        return false;
    }
    if (!m_settled && state != SealedStore::State::Open)
        return false;
    const QByteArray plain = plainOnDisk(setting);
    const SealedStore::Item item{ .name = name, .value = value.toUtf8(), .replaces = plain };
    if (!m_sealed->keep(QList<SealedStore::Item>{ item }).contains(name))
        return false;
    if (!plain.isEmpty())
        m_leaving.insert(setting.id(), plain);
    return true;
}

void INISettingsObject::settleSealed()
{
    if (!m_sealed)
        return;
    m_settled = true;
    if (m_unread)
        return;
    bool changed = false;
    for (const QString& id : std::as_const(m_sealedIds)) {
        const auto setting = getSetting(id);
        if (!setting)
            continue;
        const QString value = retrieveValue(*setting).toString();
        const QString plain = plainValue(*setting).toString();
        if (value.isEmpty())
            continue;
        if (seal(*setting, value)) {
            for (const QString& key : setting->configKeys()) {
                if (m_ini.remove(key) == 0)
                    continue;
                remember(*setting, {});
                changed = true;
            }
        } else if (plain != value) {
            // A portable copy takes it along in its own file.
            m_ini.set(setting->configKeys().first(), value);
            remember(*setting, value);
            changed = true;
        }
    }
    if (changed)
        doSave();
}

// A password entered while the file could not be read is in m_ini. It goes to the store first, so that the file never has it.
void INISettingsObject::settleBeforeSaving()
{
    if (!m_sealed || !m_settled)
        return;
    const bool wanted = m_doSave;
    m_holds++;
    settleSealed();
    m_holds--;
    m_doSave = wanted;
}

bool INISettingsObject::allSealed() const
{
    if (!m_sealed)
        return false;
    for (const QString& id : m_sealedIds) {
        const auto setting = getSetting(id);
        if (setting && !plainValue(*setting).toString().isEmpty())
            return false;
    }
    return true;
}

bool INISettingsObject::anyClosed() const
{
    if (!m_sealed)
        return false;
    for (const QString& id : m_sealedIds) {
        const auto setting = getSetting(id);
        // One that was entered again but could not be sealed is in the file, and nothing is missing then.
        if (setting && plainValue(*setting).toString().isEmpty() &&
            m_sealed->find(entryName(id)).state == SealedStore::State::Closed)
            return true;
    }
    return false;
}

void INISettingsObject::changeSetting(const Setting& setting, QVariant value)
{
    if (m_announcing == &setting)
        return;
    if (contains(setting.id())) {
        if (m_sealed && m_sealedIds.contains(setting.id()) && seal(setting, value.toString())) {
            // In the file it is gone, also when that cannot be saved before the next try.
            m_change = {};
            remember(setting, {});
            for (const QString& key : setting.configKeys())
                m_ini.remove(key);
            doSave();
            return;
        }
        remember(setting, value);
        // valid value -> set the main config, remove all the sysnonyms
        if (value.isValid()) {
            auto list = setting.configKeys();
            m_ini.set(list.takeFirst(), value);
            for (auto iter : list)
                m_ini.remove(iter);
        }
        // invalid -> remove all (just like resetSetting)
        else {
            for (auto iter : setting.configKeys())
                m_ini.remove(iter);
        }
        doSave();
    }
}

void INISettingsObject::stopSaving()
{
    m_retired = true;
    m_doSave = false;
    if (m_retry)
        m_retry->stop();
}

void INISettingsObject::doSave()
{
    if (m_retired)
        return;
    if (m_holds > 0) {
        m_doSave = true;
        return;
    }
    m_doSave = false;
    if (m_unread && !tryToRead()) {
        retryLater();
        return;
    }
    qDebug() << "Saving INI settings to" << m_filePath;
    // The first time it waits a moment for whoever has the file; after that the timer does the waiting.
    if (!m_ini.saveFile(m_filePath, m_failures > 0 ? 1 : 5)) {
        qWarning() << m_filePath << "could not be saved. The changes are kept and tried again.";
        // By now it has been refused for half a minute.
        if (m_failures >= 5)
            SetAside::notSaved(m_filePath);
        retryLater();
        return;
    }
    m_unsaved.clear();
    m_leaving.clear();
    m_failures = 0;
    if (m_retry)
        m_retry->stop();
}

void INISettingsObject::resetSetting(const Setting& setting)
{
    if (m_announcing == &setting)
        return;
    // if we have the setting, remove all the synonyms. ALL OF THEM
    if (contains(setting.id())) {
        m_change = {};
        remember(setting, {});
        if (m_sealed && m_sealedIds.contains(setting.id()))
            m_sealed->forget({ entryName(setting.id()) });
        for (auto iter : setting.configKeys())
            m_ini.remove(iter);
        doSave();
    }
}

QVariant INISettingsObject::retrieveValue(const Setting& setting)
{
    // if we have the setting, return value of the first matching synonym
    if (contains(setting.id())) {
        if (m_sealed && m_sealedIds.contains(setting.id())) {
            const QVariant plain = plainValue(setting);
            const SealedStore::Entry entry = m_sealed->find(entryName(setting.id()));
            return entry.replaced(plain.toString().toUtf8()) ? QVariant(QString::fromUtf8(entry.value)) : plain;
        }
        for (auto iter : setting.configKeys()) {
            if (m_ini.contains(iter))
                return m_ini[iter];
        }
    }
    return QVariant();
}

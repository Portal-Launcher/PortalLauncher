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
        layOver(last);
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
    layOver(fresh);
    m_ini = std::move(fresh);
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
    layOver(fresh);
    m_ini = std::move(fresh);
    m_unread = false;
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
        if (saved && !m_doSave)
            m_unsaved.clear();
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

void INISettingsObject::changeSetting(const Setting& setting, QVariant value)
{
    if (m_announcing == &setting)
        return;
    if (contains(setting.id())) {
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
        for (auto iter : setting.configKeys())
            m_ini.remove(iter);
        doSave();
    }
}

QVariant INISettingsObject::retrieveValue(const Setting& setting)
{
    // if we have the setting, return value of the first matching synonym
    if (contains(setting.id())) {
        for (auto iter : setting.configKeys()) {
            if (m_ini.contains(iter))
                return m_ini[iter];
        }
    }
    return QVariant();
}

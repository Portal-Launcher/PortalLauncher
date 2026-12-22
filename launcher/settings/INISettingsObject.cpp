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
#include "SealedStore.h"
#include "Setting.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QPointer>
#include <QThreadPool>

#include <utility>

namespace {
QString entryName(const QString& id)
{
    return QStringLiteral("setting:") + id;
}
}  // namespace

INISettingsObject::INISettingsObject(QStringList paths, QObject* parent) : SettingsObject(parent)
{
    auto first_path = paths.constFirst();
    for (auto path : paths) {
        if (!QFile::exists(path))
            continue;

        if (path != first_path && QFile::exists(path)) {
            // Copy the fallback to the preferred path.
            QFile::copy(path, first_path);
            qDebug() << "Copied settings from" << path << "to" << first_path;
            break;
        }
    }

    m_filePath = first_path;
    m_ini.loadFile(first_path);
}

INISettingsObject::INISettingsObject(QString path, QObject* parent) : SettingsObject(parent)
{
    m_filePath = path;
    m_ini.loadFile(path);
}

void INISettingsObject::setFilePath(const QString& filePath)
{
    m_filePath = filePath;
}

bool INISettingsObject::reload()
{
    if (!m_ini.loadFile(m_filePath)) {
        return false;
    }

    bool suspendSavePrev = m_suspendSave;
    bool doSavePrev = m_doSave;

    m_suspendSave = true;
    bool result = SettingsObject::reload();

    m_suspendSave = suspendSavePrev;
    m_doSave = doSavePrev;
    return result;
}

void INISettingsObject::suspendSave()
{
    Q_ASSERT(!m_suspendSave);
    m_suspendSave = true;
}

void INISettingsObject::resumeSave()
{
    Q_ASSERT(m_suspendSave);
    m_suspendSave = false;
    if (m_doSave) {
        doSave();
    }
}

void INISettingsObject::setInBackground(const QString& id, const QVariant& value)
{
    // Somebody holds the saves already; the value goes out with theirs.
    if (m_suspendSave) {
        set(id, value);
        return;
    }
    m_suspendSave = true;
    set(id, value);
    m_doSave = false;
    QPointer<INISettingsObject> self(this);
    QThreadPool::globalInstance()->start([self, ini = m_ini, path = m_filePath]() mutable {
        ini.saveFile(path);
        if (QCoreApplication* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(
                app,
                [self] {
                    if (self)
                        self->resumeSave();
                },
                Qt::QueuedConnection);
        }
    });
}

void INISettingsObject::setSealed(SealedStore* store, const QStringList& ids)
{
    m_sealed = store;
    m_sealedIds = ids;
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
            for (const QString& key : setting->configKeys())
                changed = m_ini.remove(key) > 0 || changed;
        } else if (plain != value) {
            // A portable copy takes it along in its own file.
            m_ini.set(setting->configKeys().first(), value);
            changed = true;
        }
    }
    if (changed)
        doSave();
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
    if (contains(setting.id())) {
        if (m_sealed && m_sealedIds.contains(setting.id()) && seal(setting, value.toString())) {
            for (const QString& key : setting.configKeys())
                m_ini.remove(key);
            doSave();
            return;
        }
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

void INISettingsObject::doSave()
{
    if (m_suspendSave) {
        m_doSave = true;
    } else {
        qDebug() << "Saving INI settings to" << m_filePath;
        if (m_ini.saveFile(m_filePath))
            m_leaving.clear();
    }
}

void INISettingsObject::resetSetting(const Setting& setting)
{
    // if we have the setting, remove all the synonyms. ALL OF THEM
    if (contains(setting.id())) {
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

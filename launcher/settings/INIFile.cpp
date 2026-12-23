// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2023 flowln <flowlnlnln@gmail.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "settings/INIFile.h"

#include <AssertHelpers.h>
#include <FileSystem.h>
#include "BuildConfig.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QStringList>
#include <QTemporaryFile>
#include <QTextStream>
#include <QUuid>

#include <QSettings>
#include <utility>
#include "Json.h"
#include "KeptFile.h"
#include "SetAside.h"

INIFile::INIFile() = default;

namespace {

QString& workFolder()
{
    static QString s_folder;
    return s_folder;
}

QString workFile(const QString& id)
{
    return QDir(workFolder().isEmpty() ? QDir::tempPath() : workFolder()).filePath(QStringLiteral("settings.%1.part").arg(id));
}

}  // namespace

void INIFile::workIn(const QString& folder)
{
    workFolder() = folder;
    if (folder.isEmpty())
        return;
    // What a Portal that was killed in the middle of written() or load() left. QSettings writes through one more file, and
    // has a lock. Another Portal may be writing its own this very moment.
    const QDateTime before = QDateTime::currentDateTime().addSecs(-60);
    static const QRegularExpression s_ours(
        QStringLiteral("^settings\\.([0-9a-f]{32}|[A-Za-z]{6})\\.part(\\.lock|\\.[A-Za-z0-9]{6})?$"));
    for (const QFileInfo& left : QDir(folder).entryInfoList({ QStringLiteral("settings.*.part*") }, QDir::Files | QDir::Hidden)) {
        if (s_ours.match(left.fileName()).hasMatch() && left.lastModified() < before)
            QFile::remove(left.absoluteFilePath());
    }
}

bool INIFile::saveFile(const QString& fileName, int tries)
{
    if (!contains("ConfigVersion")) {
        insert("ConfigVersion", "1.3");
    }
    const auto bytes = written();
    if (!bytes) {
        qCritical() << "The settings for" << fileName << "could not be written down";
        return false;
    }
    // Portal's own settings hold the Modrinth sign-in, a CurseForge key and a proxy's password: for this user alone.
    const bool secret = QFileInfo(fileName).fileName() == BuildConfig.LAUNCHER_CONFIGFILE;
    const QFileDevice::Permissions rights = secret ? QFileDevice::ReadOwner | QFileDevice::WriteOwner : QFileDevice::Permissions{};
    if (const QString why = KeptFile::save(fileName, *bytes, rights, tries); !why.isEmpty()) {
        qCritical() << "Could not save INI file" << fileName << ":" << why;
        return false;
    }
    return true;
}

// QSettings keeps what it could not write under the name of the file and writes it later, by itself, over whatever is there
// by then. So it only ever gets a name of its own, and what it made goes to the real one in one step.
// Not beside the real one: an instance can be copied or packed at that moment, and this file would be gone again before its
// turn came.
std::optional<QByteArray> INIFile::written() const
{
    const QString own = workFile(QUuid::createUuid().toString(QUuid::Id128));
    const auto cleanUp = qScopeGuard([own] { QFile::remove(own); });
    {
        QSettings settingsObj{ own, QSettings::Format::IniFormat };
        settingsObj.setFallbacksEnabled(false);
        for (auto iter = begin(); iter != end(); iter++)
            settingsObj.setValue(iter.key(), iter.value());
        settingsObj.sync();
        if (settingsObj.status() != QSettings::Status::NoError)
            return {};
    }
    KeptFile::State state = KeptFile::State::NotRead;
    return KeptFile::bytesOf(own, &state);
}

namespace {

QString unescape(const QString& orig)
{
    QString out;
    QChar prev = QChar::Null;
    for (auto c : orig) {
        if (prev == '\\') {
            if (c == 'n') {
                out += '\n';
            } else if (c == 't') {
                out += '\t';
            } else if (c == '#') {
                out += '#';
            } else {
                out += c;
            }
            prev = QChar::Null;
        } else {
            if (c == '\\') {
                prev = c;
                continue;
            }
            out += c;
            prev = QChar::Null;
        }
    }
    return out;
}

QString unquote(QString str)
{
    if ((str.contains(QChar(';')) || str.contains(QChar('=')) || str.contains(QChar(','))) && str.endsWith("\"") && str.startsWith("\"")) {
        str = str.removeFirst().removeLast();
    }
    return str;
}

bool parseOldFileFormat(QIODevice& device, QSettings::SettingsMap& map)
{
    QTextStream in(device.readAll());
    QStringList lines = in.readAll().split('\n');
    for (int i = 0; i < lines.count(); i++) {
        QString& lineRaw = lines[i];
        // Ignore comments.
        qsizetype commentIndex = 0;
        QString line = lineRaw;
        // Search for comments until no more escaped # are available
        while ((commentIndex = line.indexOf('#', commentIndex + 1)) != -1) {
            if (commentIndex > 0 && line.at(commentIndex - 1) == '\\') {
                continue;
            }
            line = line.left(lineRaw.indexOf('#')).trimmed();
        }

        auto eqPos = line.indexOf('=');
        if (eqPos == -1) {
            continue;
        }
        QString key = line.left(eqPos).trimmed();
        QString valueStr = line.right(line.length() - eqPos - 1).trimmed();

        valueStr = unquote(unescape(valueStr));

        QVariant value(valueStr);
        map.insert(key, value);
    }

    return true;
}

QVariant migrateQByteArrayToBase64(const QString& key, QVariant value)
{
    static const QStringList s_otherByteArrays = { "MainWindowState",       "MainWindowGeometry", "ConsoleWindowState",
                                                   "ConsoleWindowGeometry", "PagedGeometry",      "NewInstanceGeometry",
                                                   "ModDownloadGeometry",   "RPDownloadGeometry", "TPDownloadGeometry",
                                                   "ShaderDownloadGeometry" };
    if (key.startsWith("UI/") && key.endsWith("_Page/Columns")) {
        return QString::fromUtf8(value.toByteArray().toBase64());
    }
    if (s_otherByteArrays.contains(key)) {
        return QString::fromUtf8(value.toByteArray());
    }
    if (key == "linkedInstances") {
        return Json::fromStringList(value.toStringList());
    }
    if (key == "Env") {
        return Json::fromMap(value.toMap());
    }
    return value;
}

// A line QSettings can read: blank, a comment, a whole [section] or key=value.
bool readableLine(const QByteArray& raw)
{
    const QByteArray line = raw.trimmed();
    if (line.isEmpty() || line.startsWith(';') || line.startsWith('#'))
        return true;
    if (line.startsWith('['))
        return line.endsWith(']') && line.size() > 2;
    return line.indexOf('=') > 0;
}

}  // namespace

bool INIFile::loadFile(const QString& fileName)
{
    return load(fileName) == Load::Read;
}

INIFile::Load INIFile::load(const QString& fileName, int tries)
{
    KeptFile::State state = KeptFile::State::NotRead;
    const auto bytes = KeptFile::bytesOf(fileName, &state, tries);
    if (!bytes)
        return state == KeptFile::State::Missing ? Load::Missing : Load::Unreadable;

    // A damaged file is copied aside before anything can write over it, and read as far as it goes:
    // a line that cannot be read loses that line, not the file.
    QList<QByteArray> kept;
    int dropped = 0;
    bool saysSomething = false;
    for (const QByteArray& line : bytes->split('\n')) {
        if (line.contains('\0') || !readableLine(line)) {
            dropped++;
        } else {
            kept.append(line);
            const QByteArray text = line.trimmed();
            saysSomething = saysSomething || (text.indexOf('=') > 0 && !text.startsWith(';') && !text.startsWith('#'));
        }
    }
    bool safe = true;
    if (bytes->isEmpty())
        safe = SetAside::keep(fileName, QObject::tr("It was empty."));
    else if (dropped > 0)
        safe = SetAside::keep(fileName, QObject::tr("%n line(s) in it could not be read and were left out.", nullptr, dropped));
    m_damaged = safe && (bytes->isEmpty() || dropped > 0);
    // Without a copy the next save would take what could not be read with it.
    if (!safe)
        return Load::Unreadable;

    if (dropped == 0 && loadReadable(fileName, fileName) && (!isEmptyButForVersion() || !saysSomething))
        return Load::Read;
    // Lines were left out, or somebody took the file between the two reads. QSettings remembers what it saw under a name, so
    // what was read above goes to it under one of its own, as in written().
    clear();
    QTemporaryFile own(workFile(QStringLiteral("XXXXXX")));
    if (!own.open() || own.write(kept.join('\n')) < 0)
        return Load::Unreadable;
    own.close();
    return loadReadable(own.fileName(), fileName) ? Load::Read : Load::Unreadable;
}

bool INIFile::isEmptyButForVersion() const
{
    return isEmpty() || (size() == 1 && contains("ConfigVersion"));
}

bool INIFile::loadReadable(const QString& path, const QString& fileName)
{
    QSettings settingsObj{ path, QSettings::Format::IniFormat };
    settingsObj.setFallbacksEnabled(false);

    if (auto status = settingsObj.status(); status != QSettings::Status::NoError) {
        if (status == QSettings::Status::AccessError) {
            qCritical() << "An access error occurred while loading INI file" << fileName;
            return false;
        }
        // Lines that look right but QSettings still turned down. What it could read is kept, and so is a copy.
        qCritical() << "A format error occurred while loading INI file" << fileName << "(is the file malformed or corrupted?)";
        if (!fileName.isEmpty())
            m_damaged = SetAside::keep(fileName, QObject::tr("Parts of it could not be read and were left out.")) || m_damaged;
    }
    if (!settingsObj.value("ConfigVersion").isValid()) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return false;
        }
        QSettings::SettingsMap map;
        parseOldFileFormat(file, map);
        file.close();
        for (auto&& key : map.keys()) {
            auto value = migrateQByteArrayToBase64(key, map.value(key));
            insert(key, value);
        }
        insert("ConfigVersion", "1.3");
    } else if (settingsObj.value("ConfigVersion").toString() == "1.1") {
        for (auto&& key : settingsObj.allKeys()) {
            auto value = migrateQByteArrayToBase64(key, settingsObj.value(key));
            if (auto valueStr = value.toString();
                (valueStr.contains(QChar(';')) || valueStr.contains(QChar('=')) || valueStr.contains(QChar(','))) &&
                valueStr.endsWith("\"") && valueStr.startsWith("\"")) {
                insert(key, unquote(valueStr));
            } else {
                insert(key, value);
            }
        }
        insert("ConfigVersion", "1.3");
    } else if (settingsObj.value("ConfigVersion").toString() == "1.2") {
        for (auto&& key : settingsObj.allKeys()) {
            auto value = migrateQByteArrayToBase64(key, settingsObj.value(key));
            insert(key, value);
        }
        insert("ConfigVersion", "1.3");
    } else {
        for (auto&& key : settingsObj.allKeys()) {
            insert(key, settingsObj.value(key));
        }
    }
    return true;
}

bool INIFile::loadFile(const QByteArray& data)
{
    QTemporaryFile file;
    if (!file.open()) {
        return false;
    }
    file.write(data);
    file.flush();
    file.close();
    // Read as it is: the bytes come from somewhere else (a pack), so there is nothing here to set aside.
    auto loaded = loadReadable(file.fileName(), QString());
    file.remove();
    return loaded;
}

QVariant INIFile::get(const QString& key, QVariant def) const
{
    if (!this->contains(key)) {
        return def;
    }
    return this->operator[](key);
}

void INIFile::set(const QString& key, QVariant val)
{
    this->operator[](key) = std::move(val);
}

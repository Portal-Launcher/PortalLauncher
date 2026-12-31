// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2022 TheKodeToad <TheKodeToad@proton.me>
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

#include "World.h"
#include "NbtText.h"
#include <QDebug>
#include <QDir>
#include <QLoggingCategory>
#include <QString>

#include <FileSystem.h>
#include <MMCZip.h>
#include <io/stream_reader.h>
#include <tag_primitive.h>
#include <tag_string.h>
#include <sstream>
#include "GZip.h"

#include <QCoreApplication>

#include <algorithm>
#include <optional>
#include <utility>

#include "FileSystem.h"
#include "PSaveFile.h"
#include "WorldEdit.h"
#include "archive/ArchiveReader.h"

Q_STATIC_LOGGING_CATEGORY(worldLogC, "launcher.world")

using std::nullopt;
using std::optional;

GameType::GameType(std::optional<int> original) : original(original)
{
    if (!original) {
        return;
    }
    switch (*original) {
        case 0:
            type = GameType::Survival;
            break;
        case 1:
            type = GameType::Creative;
            break;
        case 2:
            type = GameType::Adventure;
            break;
        case 3:
            type = GameType::Spectator;
            break;
        default:
            break;
    }
}

QString GameType::toTranslatedString() const
{
    switch (type) {
        case GameType::Survival:
            return QCoreApplication::translate("GameType", "Survival");
        case GameType::Creative:
            return QCoreApplication::translate("GameType", "Creative");
        case GameType::Adventure:
            return QCoreApplication::translate("GameType", "Adventure");
        case GameType::Spectator:
            return QCoreApplication::translate("GameType", "Spectator");
        default:
            break;
    }
    if (original) {
        return QCoreApplication::translate("GameType", "Unknown (%1)").arg(*original);
    }
    return QCoreApplication::translate("GameType", "Undefined");
}

QString GameType::toLogString() const
{
    switch (type) {
        case GameType::Survival:
            return "Survival";
        case GameType::Creative:
            return "Creative";
        case GameType::Adventure:
            return "Adventure";
        case GameType::Spectator:
            return "Spectator";
        default:
            break;
    }
    if (original) {
        return QString("Unknown (%1)").arg(*original);
    }
    return "Undefined";
}

std::unique_ptr<nbt::tag_compound> parseLevelDat(QByteArray data)
{
    QByteArray output;
    if (!GZip::unzip(data, output)) {
        return nullptr;
    }
    std::istringstream foo(std::string(output.constData(), output.size()));
    try {
        auto pair = nbt::io::read_compound(foo);

        if (pair.first != "")
            return nullptr;

        if (pair.second == nullptr)
            return nullptr;

        return std::move(pair.second);
    } catch (const nbt::io::input_error& e) {
        qWarning() << "Unable to parse level.dat:" << e.what();
        return nullptr;
    }
}

QByteArray serializeLevelDat(nbt::tag_compound* levelInfo)
{
    std::ostringstream s;
    try {
        nbt::io::write_tag("", *levelInfo, s);
    } catch (const std::exception& e) {
        qWarning() << "Unable to serialize level.dat:" << e.what();
        return QByteArray();
    }
    QByteArray val(s.str().data(), (int)s.str().size());
    return val;
}

QString getDatFromFS(const QFileInfo& root, QString file)
{
    QDir worldDir(root.filePath());
    if (!root.isDir() || !worldDir.exists(file)) {
        return QString();
    }
    return worldDir.absoluteFilePath(file);
}

QString getLevelDatFromFS(const QFileInfo& file)
{
    return getDatFromFS(file, "level.dat");
}

QByteArray getDatDataFromFS(const QFileInfo& root, QString file)
{
    auto fullFilePath = getDatFromFS(root, file);
    if (fullFilePath.isNull()) {
        return QByteArray();
    }
    QFile f(fullFilePath);
    if (!f.open(QIODevice::ReadOnly)) {
        return QByteArray();
    }
    return f.readAll();
}

QByteArray getLevelDatDataFromFS(const QFileInfo& file)
{
    return getDatDataFromFS(file, "level.dat");
}

QByteArray getWorldGenDataFromFS(const QFileInfo& file)
{
    return getDatDataFromFS(file, "data/minecraft/world_gen_settings.dat");
}

bool putLevelDatDataToFS(const QFileInfo& file, QByteArray& data)
{
    auto fullFilePath = getLevelDatFromFS(file);
    if (fullFilePath.isNull()) {
        return false;
    }
    PSaveFile f(fullFilePath);
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }
    QByteArray compressed;
    if (!GZip::zip(data, compressed)) {
        return false;
    }
    if (f.write(compressed) != compressed.size()) {
        f.cancelWriting();
        return false;
    }
    return f.commit();
}

namespace {

const QString kLevelDat = QStringLiteral("level.dat");

bool isLevelDat(const QString& path)
{
    return QFileInfo(path).fileName().compare(kLevelDat, Qt::CaseInsensitive) == 0;
}

// Windows and older programs write .ZIP.
bool isZip(const QFileInfo& file)
{
    return file.isFile() && file.suffix().compare(QLatin1String("zip"), Qt::CaseInsensitive) == 0;
}

}  // namespace

World::World(const QFileInfo& file)
{
    repath(file);
}

QList<World> World::worldsIn(const QFileInfo& file)
{
    QStringList places;
    if (isZip(file)) {
        MMCZip::ArchiveReader reader(file.absoluteFilePath());
        reader.takeWhatIsThere();
        if (const auto result = reader.parse([&places](MMCZip::ArchiveReader::File* entry) -> Result<bool> {
                if (const QString path = entry->filename(); isLevelDat(path))
                    places.append(path.chopped(kLevelDat.length()));
                return false;
            });
            !result) {
            qWarning() << "Failed to look for worlds in the zip:" << result.error();
        }
        const QStringList all = places;
        places.removeIf([&all](const QString& place) {
            return std::any_of(all.begin(), all.end(), [&place](const QString& other) { return other.length() < place.length() && place.startsWith(other); });
        });
        places.removeDuplicates();
    } else {
        places.append(QString());
    }

    QList<World> worlds;
    for (const QString& place : std::as_const(places)) {
        World world(file);
        if (isZip(file))
            world.m_wantedOffsetPath = place;
        world.loadMetadata();
        if (world.isValid())
            worlds.append(world);
    }
    return worlds;
}

void World::repath(const QFileInfo& file)
{
    m_containerFile = file;
    m_folderName = file.fileName();
    m_metadataLoaded = false;
    if (isZip(file)) {
        m_iconFile = QString();
        m_isValid = true;
    } else if (file.isDir()) {
        QFileInfo assumedIconPath(file.absoluteFilePath() + "/icon.png");
        if (assumedIconPath.exists()) {
            m_iconFile = assumedIconPath.absoluteFilePath();
        }
        m_isValid = QFileInfo(file.absoluteFilePath() + "/level.dat").exists();
    } else {
        m_isValid = false;
    }
}

void World::loadMetadata()
{
    if (m_metadataLoaded) {
        return;
    }
    if (isZip(m_containerFile)) {
        readFromZip(m_containerFile);
    } else if (m_containerFile.isDir()) {
        readFromFS(m_containerFile);
    }
    m_metadataLoaded = true;
}

bool World::resetIcon()
{
    if (m_iconFile.isNull()) {
        return false;
    }
    if (QFile(m_iconFile).remove()) {
        m_iconFile = QString();
        return true;
    }
    return false;
}

int64_t loadSeed(QByteArray data);

void World::readFromFS(const QFileInfo& file)
{
    auto bytes = getLevelDatDataFromFS(file);
    if (bytes.isEmpty()) {
        m_isValid = false;
        return;
    }
    loadFromLevelDat(bytes);
    m_levelDatTime = file.lastModified();
    if (m_randomSeed == 0) {
        bytes = getWorldGenDataFromFS(file);
        if (!bytes.isEmpty()) {
            m_randomSeed = loadSeed(bytes);
        }
    }
}

void World::readFromZip(const QFileInfo& file)
{
    MMCZip::ArchiveReader r(file.absoluteFilePath());
    r.takeWhatIsThere();

    m_isValid = false;
    if (const auto result = r.parse([this](MMCZip::ArchiveReader::File* file) -> Result<bool> {
            auto filePath = file->filename();
            if (isLevelDat(filePath) && (!m_wantedOffsetPath || filePath.chopped(kLevelDat.length()) == *m_wantedOffsetPath)) {
                m_containerOffsetPath = filePath.chopped(kLevelDat.length());
                m_levelDatTime = file->dateTime();
                TRY_INTO(const auto& data, file->readAll())
                loadFromLevelDat(data);
                m_isValid = true;
                return true;
            }
            return false;
        });
        !result) {
        qWarning() << "Failed to read world from zip:" << result.error();
    }
}

bool World::install(const QString& to, const QString& name, QString* error)
{
    if (m_containerFile.isDir()) {
        // Whole or not at all, and not while a game is writing into it.
        const QString folder = !name.isEmpty() ? name : !m_actualName.isEmpty() ? m_actualName : m_folderName;
        const QString why = WorldEdit::copyTo(m_containerFile.filePath(), to, folder, name);
        if (!why.isEmpty())
            qWarning() << "Failed to copy the world" << m_containerFile.filePath() << ":" << why;
        if (error)
            *error = why;
        return why.isEmpty();
    }
    // Its name, and which folder of the zip it is, are only known once it was read.
    loadMetadata();
    if (!m_isValid)
        return false;
    const QString folder = FS::DirNameFromString(m_actualName, { to });
    if (folder.isEmpty())
        return false;
    auto finalPath = FS::PathCombine(to, folder);
    if (!FS::ensureFolderPathExists(finalPath)) {
        return false;
    }
    bool ok = false;
    if (m_containerFile.isFile()) {
        MMCZip::ArchiveReader zip(m_containerFile.absoluteFilePath());
        const auto unpacked = MMCZip::extractSubDir(&zip, m_containerOffsetPath, finalPath, ArchiveRules::Source::Stranger);
        ok = unpacked && !unpacked->isEmpty();
        if (!unpacked) {
            qWarning() << "Failed to unpack the world" << m_containerFile.absoluteFilePath() << ":" << unpacked.error();
            if (error)
                *error = unpacked.error();
        }
    }
    if (!ok) {
        // The folder was made for this world a moment ago. Part of a world is not left to look like one.
        FS::deletePath(finalPath);
    }

    if (ok && !name.isEmpty() && m_actualName != name) {
        QFileInfo finalPathInfo(finalPath);
        World newWorld(finalPathInfo);
        if (newWorld.isValid()) {
            newWorld.rename(name);
        }
    }
    return ok;
}

bool World::rename(const QString& newName)
{
    if (m_containerFile.isFile()) {
        return false;
    }

    auto data = getLevelDatDataFromFS(m_containerFile);
    if (data.isEmpty()) {
        return false;
    }

    auto worldData = parseLevelDat(data);
    if (!worldData) {
        return false;
    }
    nbt::value* valPtr = nullptr;
    try {
        valPtr = &worldData->at("Data");
    } catch (const std::out_of_range&) {
        return false;
    }
    auto& val = *valPtr;
    if (val.get_type() != nbt::tag_type::Compound) {
        return false;
    }
    auto& dataCompound = val.as<nbt::tag_compound>();
    dataCompound.put("LevelName", nbt::value_initializer(NbtText::write(newName)));
    data = serializeLevelDat(worldData.get());
    if (data.isEmpty()) {
        return false;
    }

    putLevelDatDataToFS(m_containerFile, data);

    m_actualName = newName;

    QDir parentDir(m_containerFile.absoluteFilePath());
    parentDir.cdUp();
    QFile container(m_containerFile.absoluteFilePath());
    auto dirName = FS::DirNameFromString(m_actualName, { parentDir.absolutePath() });
    container.rename(parentDir.absoluteFilePath(dirName));

    return true;
}

namespace {

optional<QString> read_string(nbt::value& parent, const char* name)
{
    try {
        auto& namedValue = parent.at(name);
        if (namedValue.get_type() != nbt::tag_type::String) {
            return nullopt;
        }
        auto& tag_str = namedValue.as<nbt::tag_string>();
        return NbtText::read(tag_str.get());
    } catch ([[maybe_unused]] const std::out_of_range& e) {
        // fallback for old world formats
        qWarning() << "String NBT tag" << name << "could not be found.";
        return nullopt;
    } catch ([[maybe_unused]] const std::bad_cast& e) {
        // type mismatch
        qWarning() << "NBT tag" << name << "could not be converted to string.";
        return nullopt;
    }
}

optional<int64_t> read_long(nbt::value& parent, const char* name)
{
    try {
        auto& namedValue = parent.at(name);
        if (namedValue.get_type() != nbt::tag_type::Long) {
            return nullopt;
        }
        auto& tag_str = namedValue.as<nbt::tag_long>();
        return tag_str.get();
    } catch ([[maybe_unused]] const std::out_of_range& e) {
        // fallback for old world formats
        qWarning() << "Long NBT tag" << name << "could not be found.";
        return nullopt;
    } catch ([[maybe_unused]] const std::bad_cast& e) {
        // type mismatch
        qWarning() << "NBT tag" << name << "could not be converted to long.";
        return nullopt;
    }
}

optional<int> read_int(nbt::value& parent, const char* name)
{
    try {
        auto& namedValue = parent.at(name);
        if (namedValue.get_type() != nbt::tag_type::Int) {
            return nullopt;
        }
        auto& tag_str = namedValue.as<nbt::tag_int>();
        return tag_str.get();
    } catch ([[maybe_unused]] const std::out_of_range& e) {
        // fallback for old world formats
        qWarning() << "Int NBT tag" << name << "could not be found.";
        return nullopt;
    } catch ([[maybe_unused]] const std::bad_cast& e) {
        // type mismatch
        qWarning() << "NBT tag" << name << "could not be converted to int.";
        return nullopt;
    }
}

GameType read_gametype(nbt::value& parent, const char* name)
{
    return GameType(read_int(parent, name));
}

// A byte that says yes or no; not there is no.
bool read_flag(nbt::value& parent, const char* name)
{
    try {
        auto& namedValue = parent.at(name);
        if (namedValue.get_type() != nbt::tag_type::Byte)
            return false;
        return namedValue.as<nbt::tag_byte>().get() != 0;
    } catch ([[maybe_unused]] const std::out_of_range& e) {
        return false;
    } catch ([[maybe_unused]] const std::bad_cast& e) {
        return false;
    }
}

}  // namespace

int64_t loadSeed(QByteArray data)
{
    auto levelData = parseLevelDat(data);
    if (!levelData) {
        return 0;
    }

    nbt::value* valPtr = nullptr;
    try {
        valPtr = &levelData->at("data");
    } catch (const std::out_of_range&) {
        return 0;
    }
    nbt::value& val = *valPtr;

    try {
        return read_long(val, "seed").value_or(0);
    } catch (const std::out_of_range&) {
    }
    return 0;
}

void World::loadFromLevelDat(QByteArray data)
{
    auto levelData = parseLevelDat(data);
    if (!levelData) {
        m_isValid = false;
        return;
    }

    nbt::value* valPtr = nullptr;
    try {
        valPtr = &levelData->at("Data");
    } catch (const std::out_of_range& e) {
        qWarning().nospace() << "Unable to read NBT tags from " << m_folderName << ": " << e.what();
        m_isValid = false;
        return;
    }
    nbt::value& val = *valPtr;

    m_isValid = val.get_type() == nbt::tag_type::Compound;
    if (!m_isValid)
        return;

    auto name = read_string(val, "LevelName");
    m_actualName = name ? *name : m_folderName;

    auto timestamp = read_long(val, "LastPlayed");
    m_lastPlayed = timestamp ? QDateTime::fromMSecsSinceEpoch(*timestamp) : m_levelDatTime;

    m_gameType = read_gametype(val, "GameType");
    m_hardcore = read_flag(val, "hardcore");
    m_cheats = read_flag(val, "allowCommands");
    m_difficulty.clear();
    auto& fields = val.as<nbt::tag_compound>();
    if (fields.has_key("difficulty_settings", nbt::tag_type::Compound)) {
        // Since 26.1.
        auto& settings = fields.at("difficulty_settings");
        m_hardcore = m_hardcore || read_flag(settings, "hardcore");
        if (settings.as<nbt::tag_compound>().has_key("difficulty", nbt::tag_type::String))
            m_difficulty = read_string(settings, "difficulty").value_or(QString());
    } else if (fields.has_key("Difficulty", nbt::tag_type::Byte)) {
        static const char* const levels[] = { "peaceful", "easy", "normal", "hard" };
        const int level = fields.at("Difficulty").as<nbt::tag_byte>().get();
        if (level >= 0 && level < 4)
            m_difficulty = QString::fromLatin1(levels[level]);
    }

    m_dataVersion = fields.has_key("DataVersion", nbt::tag_type::Int) ? fields.at("DataVersion").as<nbt::tag_int>().get() : 0;
    m_savedBy.clear();
    if (fields.has_key("Version", nbt::tag_type::Compound)) {
        auto& version = fields.at("Version");
        if (version.as<nbt::tag_compound>().has_key("Name", nbt::tag_type::String))
            m_savedBy = read_string(version, "Name").value_or(QString()).left(40);
    }
    // A day is 24,000 ticks, slept through or not.
    m_days = -1;
    if (fields.has_key("DayTime", nbt::tag_type::Long))
        m_days = static_cast<int>(std::clamp<int64_t>(fields.at("DayTime").as<nbt::tag_long>().get() / 24000, 0, 10'000'000));

    optional<int64_t> randomSeed;
    try {
        auto& WorldGen_val = val.at("WorldGenSettings");
        randomSeed = read_long(WorldGen_val, "seed");
    } catch (const std::out_of_range&) {
    }
    if (!randomSeed) {
        randomSeed = read_long(val, "RandomSeed");
    }
    m_randomSeed = randomSeed ? *randomSeed : 0;

    // Every world of every instance is read at start (Home, the palette), so this is off unless asked for.
    qCDebug(worldLogC) << "World" << m_actualName << "last played" << m_lastPlayed.toString() << "seed" << m_randomSeed << "size" << m_size
                       << m_gameType.toLogString();
}

bool World::destroy()
{
    if (!m_isValid)
        return false;

    if (m_containerFile.isDir() && WorldEdit::inUse(m_containerFile.filePath()))
        return false;

    if (FS::trash(m_containerFile.filePath()))
        return true;

    if (m_containerFile.isDir()) {
        return WorldEdit::deleteWhole(m_containerFile.filePath());
    } else if (m_containerFile.isFile()) {
        QFile file(m_containerFile.absoluteFilePath());
        return file.remove();
    }
    return true;
}

bool World::operator==(const World& other) const
{
    return m_isValid == other.m_isValid && folderName() == other.folderName();
}

bool World::isSymLinkUnder(const QString& instPath) const
{
    if (isSymLink())
        return true;

    auto instDir = QDir(instPath);

    auto relAbsPath = instDir.relativeFilePath(m_containerFile.absoluteFilePath());
    auto relCanonPath = instDir.relativeFilePath(m_containerFile.canonicalFilePath());

    return relAbsPath != relCanonPath;
}

bool World::isMoreThanOneHardLink() const
{
    if (m_containerFile.isDir()) {
        return FS::hardLinkCount(QDir(m_containerFile.absoluteFilePath()).filePath("level.dat")) > 1;
    }
    return FS::hardLinkCount(m_containerFile.absoluteFilePath()) > 1;
}

void World::setSize(int64_t size)
{
    m_size = size;
}

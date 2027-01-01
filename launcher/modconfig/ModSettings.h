// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

#include "ConfigFile.h"

// Every settings file of the mods in an instance, and whose it is. Both windows show them from here.
//
// Reading goes through a folder of files and the jars of the mods: for a worker thread. So does writing.
namespace ModConfig {

struct Settings {
    // Absolute, and as a person would say it: "config/jei/jei-client.toml".
    QString file;
    QString shown;
    // The world whose settings these are. Forge and NeoForge keep what belongs to the rules of a world with it.
    QString world;
    // Whose it is. A file nobody claims goes by its own name, with no id.
    QString modId;
    QString owner;
    std::shared_ptr<const File> read;
    // The same file as the pack brought it, when it did and that is known.
    std::shared_ptr<const File> brought;

    bool editable() const { return read && read->isValid() && !read->values().isEmpty(); }
};

// What one of them was before anybody touched it: what the mod says its default is, or else what the pack chose.
struct Original {
    enum class Of { Nobody, Mod, Pack };
    Of of = Of::Nobody;
    QString text;
};
Original originalOf(const Settings& settings, const Value& value);
bool isChanged(const Settings& settings, const Value& value);

// The mods of a folder by id, with their names.
using ModNames = QHash<QString, QString>;
ModNames modNames(const QString& modsFolder);

// Which of these mods a file in the config folder is from, by its name: "create-client.toml", "sodium-options.json",
// "jei/blacklist.cfg". Empty when none of them has that name.
QString modOf(const QString& pathInConfig, const ModNames& mods);

// Sorted by owner and then by file. `instanceRoot` is where the pack's own copies are looked for.
QList<Settings> read(const QString& gameRoot, const QString& instanceRoot, const ModNames& mods, const std::function<bool()>& stopped = {});
// The same file again, after it was written.
std::shared_ptr<const File> readFile(const QString& file);

struct Saved {
    bool ok = false;
    QString problem;
    // The whole file before and after, for taking it back.
    QByteArray before;
    QByteArray after;
};
// Changes one value in the file as it is now. With `copyTo`, a folder, the file as it was goes there first; without that
// copy nothing is written.
Saved write(const QString& file, const QString& key, const QString& input, const QString& copyTo);
// Puts `before` back, unless the file is no longer what the change left.
Saved takeBack(const QString& file, const Saved& saved);

}  // namespace ModConfig

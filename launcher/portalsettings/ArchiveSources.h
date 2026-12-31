// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

// Mods, resource packs and shader packs that an archive need not hold, because the site they came from still has the very
// same file. Nothing is left out on a guess: the file on the disk has the hash it was installed with, and the site was
// asked and named that hash as well.
namespace PortalSettings {

struct ElsewhereFile {
    QString path;  // within the instance folder, with ".disabled" when it was switched off
    qint64 size = 0;
    QString sha1;
    QString sha512;
    QString name;     // what the project is called
    QString source;   // modrinth or curseforge
    QString project;
    QString version;  // of the file, as the site numbers it
    // Where it can be had, best first. Empty until a site has said that it has it.
    QStringList urls;
    // The small file beside it that says where it came from, within the instance folder.
    QString index;
    // What that said. Only kept for a file that is missing: Portal drops the index of a mod that is not there.
    QString indexText;

    // Of the file as it was read, to tell whether it changed since. Not written down.
    qint64 modifiedMs = 0;

    // The name a player knows: the project's, else the file's.
    QString title() const;
    bool disabled() const { return path.endsWith(QLatin1String(".disabled")); }

    QJsonObject toJson() const;
    // One without a path inside the instance, a hash or an address is not usable and comes back with an empty path.
    static ElsewhereFile fromJson(const QJsonObject& json);
};

// Smaller ones are packed: the list would hardly be shorter than they are.
constexpr qint64 LeastElsewhere = 200 * 1024;

QJsonArray toJson(const QList<ElsewhereFile>& files);
QList<ElsewhereFile> filesFromJson(const QJsonArray& json);

// The files that came from a site and are still what they were then. Reads and hashes them, so on a worker. No addresses yet.
QList<ElsewhereFile> filesFromSites(const QString& instanceRoot, const std::atomic_bool* cancel = nullptr);

// What to ask: one request for each site. Empty when there is nothing to ask it.
QByteArray modrinthQuestion(const QList<ElsewhereFile>& files);
QByteArray curseforgeQuestion(const QList<ElsewhereFile>& files);
// Notes the addresses out of an answer, only for files the site has with the same hash and size.
void takeModrinthAnswer(QList<ElsewhereFile>& files, const QByteArray& answer);
void takeCurseforgeAnswer(QList<ElsewhereFile>& files, const QByteArray& answer);
// The ones a site has.
QList<ElsewhereFile> confirmed(const QList<ElsewhereFile>& files);

// Whether the file is still the one that was hashed.
bool unchanged(const QString& instanceRoot, const ElsewhereFile& file);

// Files an instance came back from its archive without, because nobody had them that moment. Written down in the instance,
// so it is known tomorrow as well and Portal can go on looking for them.
namespace MissingFiles {

QString fileName();
// Without the ones that are there by now, switched on or off.
QList<ElsewhereFile> read(const QString& instanceRoot);
// None: the note goes. Empty when it worked, else why not.
QString write(const QString& instanceRoot, const QList<ElsewhereFile>& files);
// Whether the instance has the file, switched on or off.
bool isThere(const QString& instanceRoot, const ElsewhereFile& file);
// Puts back the small file that says where it came from, when Portal has dropped it meanwhile.
void giveIndexBack(const QString& instanceRoot, const ElsewhereFile& file);

}  // namespace MissingFiles

}  // namespace PortalSettings

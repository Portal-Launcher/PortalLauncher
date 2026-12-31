// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include "KeptFile.h"
#include "updates/UpdateFacts.h"

namespace Portal {

// The mods of one instance that are held at a version on purpose. A pin is
// kept by the project the file came from, not by its file name, so it stays
// with the mod when the file is swapped for another build. They live in a
// small file next to the instance; nothing else in the launcher reads it.
class Pins {
   public:
    Pins() = default;
    explicit Pins(const QString& instanceRoot);

    static QString fileIn(const QString& instanceRoot);
    // "modrinth:AANobbMI". Empty when the file is not tracked by a site: there is nothing to hold it against.
    static QString keyFor(const QString& provider, const QString& projectId);

    // What is held already stays when the file is not to be read right now, and so does a change that is still to be written.
    void load();
    // False when it did not work. What the file says is never lost by it: one that could not be read is read first.
    bool save();
    // Whether the last save did not work, so there is a change that is only here.
    bool unsaved() const { return m_unsaved; }

    bool isPinned(const QString& key) const { return !key.isEmpty() && m_pins.contains(key); }
    QString versionOf(const QString& key) const { return m_pins.value(key); }
    QStringList keys() const { return m_pins.keys(); }
    void pin(const QString& key, const QString& version);
    // True when there was a pin to take away.
    bool unpin(const QString& key);

    // The file's contents, apart from the disk.
    static QHash<QString, QString> parse(const QByteArray& json);
    static QByteArray write(const QHash<QString, QString>& pins);

    // Of the files an update run was asked for, the ones it may touch: pinned ones are left out however they were asked for.
    static QStringList withoutPinned(const QStringList& keys, const Pins& pins);

   private:
    bool takeIn(const QByteArray& data);

    KeptFile m_file;
    QHash<QString, QString> m_pins;
    bool m_unsaved = false;
};

// The other choices about the updates of one instance, why a mod is held and the versions skipped, in a small file next to
// the pins and kept as carefully.
class UpdateChoices : public ::Updates::Choices {
   public:
    UpdateChoices() = default;
    explicit UpdateChoices(const QString& instanceRoot);

    static QString fileIn(const QString& instanceRoot);

    // As with the pins.
    void load();
    bool save();
    bool unsaved() const { return m_unsaved; }

   private:
    bool takeIn(const QByteArray& data);

    KeptFile m_file;
    bool m_unsaved = false;
};

}  // namespace Portal

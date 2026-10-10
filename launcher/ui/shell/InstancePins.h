// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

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

    void load();
    bool save() const;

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
    QString m_file;
    QHash<QString, QString> m_pins;
};

}  // namespace Portal

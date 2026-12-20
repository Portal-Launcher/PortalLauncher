// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace Portal {

// The name a picture from disk is kept under in the covers folder: the instance's id and a
// short hash of the picture, so choosing the same one again finds the same file, and a
// different one never takes the place of the last, which Cancel may still want back.
QString coverCopyName(const QString& instanceId, const QString& suffix, const QByteArray& bytes);
// The instance a file in the covers folder was kept for, empty when the name is not one of ours.
QString coverCopyOwner(const QString& fileName);
// The key a picture from disk is kept under as an icon: its own name and a short hash of it, so
// another picture with the same file name never ends up showing the one already kept.
QString iconCopyKey(const QString& baseName, const QByteArray& bytes);

// Which of the default cover pictures an instance gets. Each name picks its own
// by hash, so a cover stays put as long as the name does; when two instances
// that sit next to each other would end up with the same picture, the later one
// moves on to the next. Knows nothing about the launcher, so it can be tested alone.
class CoverPicker {
   public:
    CoverPicker() = default;
    explicit CoverPicker(QStringList names) : m_names(std::move(names)) {}

    QStringList names() const { return m_names; }
    int count() const { return static_cast<int>(m_names.size()); }
    bool contains(const QString& name) const { return m_names.contains(name); }

    // The picture a name would get on its own, as an index into names().
    int base(const QString& name) const;
    QString baseName(const QString& name) const;

    // One visible card, in the order the library shows them.
    struct Card {
        QString name;
        bool usesDefault = true;  // false when the card shows a chosen cover or a screenshot
        int group = 0;            // cards of one group are laid out together; a new group starts a new grid
    };

    // The picture for each card (an index into names(), or -1 for a card that
    // does not use a default one). In a group, no two cards beside or above each
    // other share a picture, and as long as the group has no more cards than
    // there are pictures, no picture shows twice.
    QList<int> assign(const QList<Card>& cards, int columns) const;

   private:
    QStringList m_names;
};

}  // namespace Portal

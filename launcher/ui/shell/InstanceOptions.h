// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantList>

#include "minecraft/GameOptions.h"

namespace Portal {

class InstanceItem;

// The settings in options.txt as rows, narrowed to what the search says.
class OptionRows : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    enum Roles { KeyRole = Qt::UserRole + 1, TitleRole, GroupRole, KindRole, ValueRole, ShownRole, TextRole, NumberRole, FromRole, ToRole,
                 StepRole, ChoicesRole, ClashRole };

    explicit OptionRows(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(m_shown.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(m_shown.size()); }

    void setOptions(const QList<GameOptions::Option>& options);
    void setQuery(const QString& query);
    const GameOptions::Option* find(const QString& key) const;

    // Whether a setting answers to these words: its name, its key in the file, its value or its group.
    static bool matches(const GameOptions::Option& option, const QStringList& words);

   signals:
    void countChanged();

   private:
    QList<int> filtered() const;

    QList<GameOptions::Option> m_all;
    QList<int> m_shown;
    QStringList m_words;
};

// The instance's options.txt, for the page that edits it and for the choice between OpenGL and
// Vulkan. Every change is written at once, off the interface thread and one after the other; the
// first one after the file was opened leaves a copy of it in the instance's backups folder. Nothing
// is written while the game runs, as it writes the file itself when it closes.
class InstanceOptions : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    // Nothing is read until a page that shows it is on screen.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // "" before it is read, then "ready", "missing" (the game has not run yet) or "unreadable".
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // The game is open, so the file is its to write.
    Q_PROPERTY(bool locked READ locked NOTIFY lockedChanged)
    Q_PROPERTY(QObject* rows READ rows CONSTANT)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
    // OpenGL or Vulkan: whether this Minecraft has the choice at all, the value in the file ("" when
    // it is not in there yet) and what can be chosen, [{ value, label }].
    Q_PROPERTY(bool graphicsOffered READ graphicsOffered NOTIFY graphicsChanged)
    Q_PROPERTY(QString graphics READ graphics NOTIFY graphicsChanged)
    Q_PROPERTY(QVariantList graphicsChoices READ graphicsChoices NOTIFY graphicsChanged)

   public:
    explicit InstanceOptions(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    bool active() const { return m_active; }
    void setActive(bool on);
    QString state() const { return m_state; }
    bool locked() const;
    QObject* rows() const { return m_rows; }
    QString query() const { return m_query; }
    void setQuery(const QString& query);
    bool canUndo() const { return m_last.ok && !locked(); }
    bool graphicsOffered() const;
    QString graphics() const;
    QVariantList graphicsChoices() const;

    Q_INVOKABLE void reread();
    // Returns what is wrong with the value, or nothing when it is on its way into the file.
    Q_INVOKABLE QString set(const QString& key, const QString& input);
    Q_INVOKABLE QString setGraphics(const QString& value) { return set(GameOptions::GraphicsKey, value); }
    // Takes back the last change.
    Q_INVOKABLE void undo();
    Q_INVOKABLE QString sliderWords(const QString& key, double number) const;
    // What was pressed, as the file writes it for this setting; empty when the game has no name for it.
    Q_INVOKABLE QString keyPressed(const QString& key, int qtKey, int modifiers, double scanCode) const;
    Q_INVOKABLE QString mousePressed(const QString& key, int button) const;
    Q_INVOKABLE QString unbound(const QString& key) const;
    Q_INVOKABLE void openFile();

   signals:
    void instanceChanged();
    void activeChanged();
    void stateChanged();
    void lockedChanged();
    void queryChanged();
    void canUndoChanged();
    void graphicsChanged();

   private:
    QString path() const;
    void show(const GameOptions::Contents& contents);
    void refreshRows();
    void writeNext();
    void wrote(const GameOptions::Saved& saved);

    QPointer<InstanceItem> m_item;
    OptionRows* m_rows;
    QString m_state;
    QString m_query;
    bool m_active = false;
    bool m_wasLocked = false;
    int m_generation = 0;
    // Changes that wait for the write before them, by key.
    QMap<QString, QString> m_waiting;
    bool m_writing = false;
    bool m_copied = false;
    GameOptions::Saved m_last;
    // The file as the rows show it: what was read, with the changes on their way already in it.
    Sync::OptionsDocument m_document;
};

}  // namespace Portal

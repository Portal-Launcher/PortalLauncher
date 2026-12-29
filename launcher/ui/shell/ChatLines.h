// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QString>

#include <functional>

#include "portalaccount/ChatBook.h"

namespace Portal {

// The messages of the conversation that is open, for its list. The newest is row 0, as the list grows from the bottom.
class ChatLines : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    enum Role {
        MessageIdRole = Qt::UserRole + 1,
        MineRole,
        WordsRole,       // as they were written
        AtRole,          // ms since the epoch
        StateRole,       // "" (theirs), sending, sent, delivered, failed, unsure
        WhyRole,         // why it was not sent, in words
        DayRole,         // what stands above the first message of a day: "Today", "Monday 4 May"
        ClockRole,       // "14:05"
        FirstRole,       // the first of several in a row by the same person
        LastRole,        // the last of them
        BigRole,         // a few emoji and nothing else
        FreshRole,       // the first one the player had not seen when the conversation was opened
        NewestMineRole,  // the player's newest: the one that says how far it got
    };

    explicit ChatLines(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    // `readTo`: up to where the player had read when the conversation was opened; 0 for no mark.
    // `why` gives the words for a message that was not sent.
    void show(const QList<PortalAccount::ChatNote>& notes, qint64 readTo, const std::function<QString(const QString& id)>& why);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(m_rows.size()); }

    // "Today", "Yesterday", the day of the week in the last six days, and a date before that.
    static QString dayWords(const QDateTime& at, const QDate& today);
    static bool onlyEmoji(const QString& text);

   signals:
    void countChanged();

   private:
    struct Row {
        QString id;
        bool mine = false;
        QString words;
        qint64 at = 0;
        QString state;
        QString why;
        QString day;
        QString clock;
        bool first = false;
        bool last = false;
        bool big = false;
        bool fresh = false;
        bool newestMine = false;
        bool operator==(const Row&) const = default;
    };
    QList<Row> m_rows;
};

}  // namespace Portal

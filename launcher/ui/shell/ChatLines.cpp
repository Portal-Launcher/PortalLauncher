// SPDX-License-Identifier: GPL-3.0-only
#include "ChatLines.h"

#include <QDateTime>
#include <QLocale>

#include <algorithm>

namespace Portal {

using PortalAccount::ChatNote;

namespace {

// Two messages of one person further apart than this stand by themselves.
constexpr qint64 kTogether = 5 * 60 * 1000;

QString stateOf(const ChatNote& note)
{
    if (!note.mine)
        return {};
    switch (note.state) {
        case ChatNote::State::Sending:
            return QStringLiteral("sending");
        case ChatNote::State::Kept:
        case ChatNote::State::Passed:
            return QStringLiteral("sent");
        case ChatNote::State::Delivered:
            return QStringLiteral("delivered");
        case ChatNote::State::Failed:
            return QStringLiteral("failed");
        case ChatNote::State::Unsure:
            return QStringLiteral("unsure");
    }
    return {};
}

}  // namespace

QString ChatLines::dayWords(const QDateTime& at, const QDate& today)
{
    const QDate day = at.date();
    const qint64 ago = day.daysTo(today);
    if (ago == 0)
        return tr("Today");
    if (ago == 1)
        return tr("Yesterday");
    const QLocale locale;
    if (ago > 1 && ago < 7) {
        QString name = locale.standaloneDayName(day.dayOfWeek());
        if (!name.isEmpty())
            name[0] = name.at(0).toUpper();
        return name;
    }
    return locale.toString(day, QLocale::LongFormat);
}

bool ChatLines::onlyEmoji(const QString& text)
{
    int n = 0;
    bool joined = false;
    int flags = 0;
    for (const char32_t c : text.toUcs4()) {
        if (c == U' ' || c == U'\n' || c == 0xFE0F || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0020 && c <= 0xE007F))
            continue;
        if (c == 0x200D) {
            joined = true;
            continue;
        }
        const bool flag = c >= 0x1F1E6 && c <= 0x1F1FF;
        if (!flag && !(c >= 0x1F300 && c <= 0x1FAFF) && !(c >= 0x2600 && c <= 0x27BF) && !(c >= 0x2B00 && c <= 0x2BFF) &&
            !(c >= 0x2300 && c <= 0x23FF))
            return false;
        // Two of these are one flag, and what is joined is one picture.
        if (flag && ++flags % 2 == 0)
            continue;
        if (!joined)
            ++n;
        joined = false;
    }
    return n > 0 && n <= 6;
}

void ChatLines::show(const QList<ChatNote>& notes, qint64 readTo, const std::function<QString(const QString& id)>& why)
{
    QList<Row> next;
    next.reserve(notes.size());
    const QLocale locale;
    const QDate today = QDate::currentDate();
    bool mineSeen = false;
    for (qsizetype i = 0; i < notes.size(); ++i) {
        const ChatNote& note = notes.at(i);
        // Older ones come later in the list. What lies before the page that was read is not known, so the first row of a day
        // at the very end says its day too.
        const ChatNote* before = i + 1 < notes.size() ? &notes.at(i + 1) : nullptr;
        const ChatNote* after = i > 0 ? &notes.at(i - 1) : nullptr;
        const QDateTime at = QDateTime::fromMSecsSinceEpoch(note.at);
        const auto dayOf = [](const ChatNote& one) { return QDateTime::fromMSecsSinceEpoch(one.at).date(); };
        const auto together = [&](const ChatNote& a, const ChatNote& b) {
            return a.mine == b.mine && std::abs(a.at - b.at) < kTogether && dayOf(a) == dayOf(b);
        };
        Row row;
        row.id = note.id;
        row.mine = note.mine;
        row.words = note.text;
        row.at = note.at;
        row.state = stateOf(note);
        if (note.state == ChatNote::State::Failed)
            row.why = why(note.id);
        if (!before || dayOf(*before) != at.date())
            row.day = dayWords(at, today);
        row.clock = locale.toString(at.time(), QLocale::ShortFormat);
        row.fresh = readTo > 0 && !note.mine && note.at > readTo && (!before || before->at <= readTo);
        row.first = !before || !together(*before, note) || row.fresh;
        row.last = !after || !together(*after, note);
        row.big = onlyEmoji(note.text);
        row.newestMine = note.mine && !mineSeen;
        mineSeen = mineSeen || note.mine;
        next.append(row);
    }

    // What is the same at both ends stays; what lies between is taken out and put in.
    qsizetype head = 0;
    while (head < next.size() && head < m_rows.size() && next.at(head).id == m_rows.at(head).id)
        ++head;
    qsizetype tail = 0;
    while (tail < next.size() - head && tail < m_rows.size() - head &&
           next.at(next.size() - 1 - tail).id == m_rows.at(m_rows.size() - 1 - tail).id)
        ++tail;
    const qsizetype was = m_rows.size();
    if (const qsizetype gone = m_rows.size() - head - tail; gone > 0) {
        beginRemoveRows({}, static_cast<int>(head), static_cast<int>(head + gone - 1));
        m_rows.remove(head, gone);
        endRemoveRows();
    }
    if (const qsizetype come = next.size() - head - tail; come > 0) {
        beginInsertRows({}, static_cast<int>(head), static_cast<int>(head + come - 1));
        for (qsizetype i = 0; i < come; ++i)
            m_rows.insert(head + i, next.at(head + i));
        endInsertRows();
    }
    for (qsizetype i = 0; i < next.size(); ++i)
        if (!(m_rows.at(i) == next.at(i))) {
            m_rows[i] = next.at(i);
            emit dataChanged(index(static_cast<int>(i)), index(static_cast<int>(i)));
        }
    if (was != m_rows.size())
        emit countChanged();
}

int ChatLines::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant ChatLines::data(const QModelIndex& index, int role) const
{
    if (index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Row& row = m_rows.at(index.row());
    switch (role) {
        case MessageIdRole:
            return row.id;
        case MineRole:
            return row.mine;
        case WordsRole:
            return row.words;
        case AtRole:
            return row.at;
        case StateRole:
            return row.state;
        case WhyRole:
            return row.why;
        case DayRole:
            return row.day;
        case ClockRole:
            return row.clock;
        case FirstRole:
            return row.first;
        case LastRole:
            return row.last;
        case BigRole:
            return row.big;
        case FreshRole:
            return row.fresh;
        case NewestMineRole:
            return row.newestMine;
        default:
            return {};
    }
}

QHash<int, QByteArray> ChatLines::roleNames() const
{
    return { { MessageIdRole, "messageId" },  { MineRole, "mine" }, { WordsRole, "words" }, { AtRole, "at" },
             { StateRole, "state_" },         { WhyRole, "why" },   { DayRole, "day" },     { ClockRole, "clock" },
             { FirstRole, "first" },          { LastRole, "last" }, { BigRole, "big" },     { FreshRole, "fresh" },
             { NewestMineRole, "newestMine" } };
}

}  // namespace Portal

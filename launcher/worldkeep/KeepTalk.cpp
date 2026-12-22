// SPDX-License-Identifier: GPL-3.0-only
#include "KeepTalk.h"

#include "Vault.h"

#include <QCryptographicHash>
#include <QDir>
#include <QStorageInfo>
#include <QtEndian>

#include <algorithm>
#include <utility>

namespace WorldKeep {

namespace {

// The first byte says what a message is.
constexpr char kAskList = 'L';    // mark
constexpr char kTotal = 'T';      // how much is missing over there, for whoever looks at the giving side
constexpr char kAskPieces = 'P';  // hashes
constexpr char kEnough = 'E';
constexpr char kAskKey = 'K';
constexpr char kKeyIs = 'k';      // the key, or nothing
constexpr char kListPart = 'l';   // size of the list, then the next part of it
constexpr char kPiecePart = 'p';  // hash, size of the piece, then the next part of it
constexpr char kNotHere = 'n';

constexpr qsizetype kHead = 1 + 4;
constexpr qsizetype kPieceHead = 1 + kMark + 4;
// Far more than a taker asks for at once.
constexpr qsizetype kMostAsked = 512;
constexpr qsizetype kHashesInOne = 64;
// Left free on a drive, whatever comes.
constexpr qint64 kSpare = 512LL * 1024 * 1024;

QByteArray number(qsizetype value)
{
    QByteArray out(4, Qt::Uninitialized);
    qToBigEndian(static_cast<quint32>(value), out.data());
    return out;
}
qsizetype numberAt(QByteArrayView message, qsizetype at)
{
    return static_cast<qsizetype>(qFromBigEndian<quint32>(message.data() + at));
}

}  // namespace

// ---------------------------------------------------------------------------
// Giving

KeepGiver::KeepGiver(QList<Kept> saves, QByteArray key) : m_saves(std::move(saves)), m_key(std::move(key)) {}

bool KeepGiver::hear(QByteArrayView message)
{
    if (message.isEmpty() || message.size() > kLongestMessage || m_over)
        return false;
    const QByteArrayView rest = message.sliced(1);
    switch (message.at(0)) {
        case kAskList: {
            // One save for a link.
            if (rest.size() != kMark || m_listAt >= 0 || m_refuse || m_stopped)
                return false;
            const auto it = std::find_if(m_saves.cbegin(), m_saves.cend(), [rest](const Kept& save) { return QByteArrayView(save.mark) == rest; });
            if (it == m_saves.cend()) {
                m_refuse = true;
                return true;
            }
            m_giving = *it;
            m_list = writeList(it->list);
            m_listAt = 0;
            m_pieces = std::make_unique<PieceSource>(QList<Kept>{ *it });
            // A piece goes out again when a link broke off, not without end.
            m_most = it->list.bytes() * 2 + 64LL * kPiece;
            return true;
        }
        case kTotal:
            // Only ever shown. More than the save has is nonsense.
            if (!m_pieces || rest.size() != 8 || m_wanted > 0)
                return false;
            m_wanted = std::clamp<qint64>(qFromBigEndian<qint64>(rest.data()), 1, std::max<qint64>(1, m_giving->list.bytes()));
            return true;
        case kAskPieces:
            if (!m_pieces || rest.isEmpty() || rest.size() % kMark != 0 || m_asked.size() + rest.size() / kMark > kMostAsked)
                return false;
            for (qsizetype at = 0; at < rest.size(); at += kMark) {
                const QByteArray hash = rest.sliced(at, kMark).toByteArray();
                // Only what is in the save it asked for.
                if (!m_pieces->has(hash))
                    return false;
                m_asked.enqueue(hash);
            }
            return true;
        case kAskKey:
            // Before anything else, and once.
            if (!rest.isEmpty() || m_listAt >= 0 || std::exchange(m_keyAsked, true))
                return false;
            m_keyDue = true;
            return true;
        case kEnough:
            if (!rest.isEmpty())
                return false;
            m_over = true;
            return true;
        default:
            return false;
    }
}

QByteArray KeepGiver::next()
{
    if (m_over || m_stopped)
        return {};
    if (std::exchange(m_keyDue, false))
        return QByteArray(1, kKeyIs) + m_key;
    if (std::exchange(m_refuse, false)) {
        m_stopped = true;
        return QByteArray(1, kNotHere);
    }
    if (m_listAt >= 0 && m_listAt < m_list.size()) {
        const QByteArray part = m_list.mid(m_listAt, kLongestMessage - kHead);
        m_listAt += part.size();
        return QByteArray(1, kListPart) + number(m_list.size()) + part;
    }
    if (m_piece.isEmpty()) {
        if (m_asked.isEmpty())
            return {};
        m_hash = m_asked.dequeue();
        m_piece = m_pieces->read(m_hash);
        m_pieceAt = 0;
        // Somebody took the save away, or the drive can't be read. Another PC may have it.
        if (m_piece.isEmpty() || m_sent > m_most) {
            m_stopped = true;
            return QByteArray(1, kNotHere);
        }
    }
    const QByteArray part = m_piece.mid(m_pieceAt, kLongestMessage - kPieceHead);
    const QByteArray out = QByteArray(1, kPiecePart) + m_hash + number(m_piece.size()) + part;
    m_pieceAt += part.size();
    m_sent += part.size();
    if (m_pieceAt >= m_piece.size())
        m_piece.clear();
    return out;
}

// ---------------------------------------------------------------------------
// Taking

KeepTaker::KeepTaker(Ask ask) : m_ask(std::move(ask)) {}

bool KeepTaker::hear(QByteArrayView message)
{
    if (message.isEmpty() || message.size() > kLongestMessage)
        return false;
    // What was on its way when this side had enough.
    if (m_state != State::Asking && m_state != State::Taking)
        return true;
    if (message.at(0) == kKeyIs) {
        const QByteArray key = message.sliced(1).toByteArray();
        if (!std::exchange(m_keyWaits, false) || (!key.isEmpty() && key.size() != kKey))
            return false;
        // Another one is no nonsense: that launcher didn't hear yet that there is a new one.
        if (!key.isEmpty() && printOf(key) == m_ask.print)
            m_key = key;
        if (m_ask.keyOnly)
            m_state = State::Whole;
        return true;
    }
    if (message.at(0) == kNotHere) {
        if (message.size() != 1)
            return false;
        m_state = State::NotThere;
        return true;
    }
    if (m_state == State::Asking) {
        if (message.at(0) != kListPart || message.size() <= kHead || !m_asked)
            return false;
        const qsizetype size = numberAt(message, 1);
        if (m_listSize < 0) {
            if (size > kLongestList)
                return false;
            m_listSize = size;
        }
        const QByteArrayView part = message.sliced(kHead);
        if (size != m_listSize || part.size() > m_listSize - m_list.size())
            return false;
        m_list.append(part);
        return m_list.size() < m_listSize || gotList();
    }
    if (message.at(0) != kPiecePart || message.size() <= kPieceHead)
        return false;
    const QByteArray hash = message.sliced(1, kMark).toByteArray();
    const qsizetype size = numberAt(message, 1 + kMark);
    const QByteArrayView part = message.sliced(kPieceHead);
    // Only what was asked for, one after the other, and as long as the list says.
    if (!m_waiting.contains(hash) || size != m_sizes.value(hash) || (!m_piece.isEmpty() && hash != m_hash) || part.size() > size - m_piece.size())
        return false;
    m_hash = hash;
    m_piece.append(part);
    if (m_piece.size() < size)
        return true;
    const QByteArray whole = std::exchange(m_piece, {});
    if (QCryptographicHash::hash(whole, QCryptographicHash::Sha256) != hash)
        return false;
    if (!keepPiece(m_ask.incoming, hash, whole)) {
        m_state = State::NotKept;
        return true;
    }
    m_waiting.remove(hash);
    m_done += whole.size();
    if (m_waiting.isEmpty() && m_missing.isEmpty())
        m_state = State::Whole;
    return true;
}

bool KeepTaker::gotList()
{
    // The mark came from the service, so this is the save the others mean, whoever sends it.
    if (markOf(m_list) != m_ask.mark)
        return false;
    const auto list = readList(m_list);
    if (!list || list->world != m_ask.world || list->number != m_ask.number)
        return false;

    const QList<QByteArray> missing = missingPieces(*list, m_ask.have, m_ask.incoming);
    for (const SavedFile& file : list->files) {
        for (qsizetype i = 0; i < file.pieces.size(); i++)
            m_sizes.insert(file.pieces.at(i), std::min(kPiece, file.size - i * kPiece));
    }
    qint64 travels = 0;
    for (const QByteArray& piece : missing) {
        m_missing.enqueue(piece);
        travels += m_sizes.value(piece);
    }
    // Counted from what this save needs, so after a break it goes on where it was.
    m_total = travels;

    m_roomMissing = WorldKeep::roomMissing(*list, m_ask.have, missing, m_ask.incoming, m_ask.room);
    if (m_roomMissing > 0) {
        m_state = State::NoRoom;
        return true;
    }
    m_state = m_missing.isEmpty() ? State::Whole : State::Taking;
    return true;
}

qint64 roomMissing(const SaveList& list, const QList<Kept>& have, const QList<QByteArray>& missing, const QString& incoming, std::optional<qint64> room)
{
    const PieceSource here(have);
    const QSet<QByteArray> travels(missing.cbegin(), missing.cend());
    QSet<QByteArray> counted;
    qint64 needed = kSpare;
    for (const SavedFile& file : list.files) {
        bool whole = true;
        for (qsizetype i = 0; i < file.pieces.size(); i++) {
            const QByteArray& hash = file.pieces.at(i);
            whole = whole && here.has(hash);
            if (travels.contains(hash) && !counted.contains(hash)) {
                counted.insert(hash);
                needed += std::min(kPiece, file.size - i * kPiece);
            }
        }
        // A file that changed is written anew when the save is put together. One that didn't is a second name.
        if (!whole)
            needed += file.size;
    }
    QDir().mkpath(incoming);
    const qint64 free = room ? *room : QStorageInfo(incoming).bytesAvailable();
    // Not every drive says how much it has.
    return free < 0 ? 0 : std::max<qint64>(0, needed - free);
}

QByteArray KeepTaker::next()
{
    if (m_state == State::Asking) {
        if (!m_ask.print.isEmpty() && !std::exchange(m_keyAsked, true)) {
            m_keyWaits = true;
            return QByteArray(1, kAskKey);
        }
        if (m_ask.keyOnly || m_keyWaits)
            return {};
        if (std::exchange(m_asked, true))
            return {};
        return QByteArray(1, kAskList) + m_ask.mark;
    }
    if (m_state != State::Taking)
        return std::exchange(m_saidSo, true) ? QByteArray() : QByteArray(1, kEnough);
    if (!std::exchange(m_saidTotal, true)) {
        QByteArray out(1 + 8, Qt::Uninitialized);
        out[0] = kTotal;
        qToBigEndian(m_total, out.data() + 1);
        return out;
    }
    // Asked for in small groups, before the last ones have come, so the line never waits.
    if (m_missing.isEmpty() || m_waiting.size() > m_atOnce / 2)
        return {};
    QByteArray out(1, kAskPieces);
    for (qsizetype i = std::min<qsizetype>(kHashesInOne, m_atOnce - m_waiting.size()); i > 0 && !m_missing.isEmpty(); i--) {
        const QByteArray hash = m_missing.dequeue();
        m_waiting.insert(hash);
        out += hash;
    }
    return out;
}

}  // namespace WorldKeep

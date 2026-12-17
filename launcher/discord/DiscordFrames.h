// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>

#include <optional>

// The parts of talking to Discord on this PC that need no socket: how a message is cut into
// frames, where the socket may be, when to try again and how often to send.
namespace PortalDiscord {

// Every frame is this number and the length of its body, both 32 bits little-endian, then the body as JSON.
enum class Op : quint32 { Handshake = 0, Frame = 1, Close = 2, Ping = 3, Pong = 4 };

inline constexpr qsizetype kFrameHeader = 8;
// Discord's own library keeps a frame under 64 KB. Longer than this is not Discord talking.
inline constexpr quint32 kMaxFrameBody = 1024 * 1024;

struct Frame {
    Op op = Op::Frame;
    QByteArray body;

    // Empty when the body is not a JSON object.
    QJsonObject json() const;
};

// Header and body in one piece: Discord reads them with one read and wants them written with one write.
QByteArray encodeFrame(Op op, const QByteArray& body);
QByteArray encodeFrame(Op op, const QJsonObject& body);

// Puts frames back together from however many bytes arrive at a time.
class FrameReader {
   public:
    void feed(const QByteArray& bytes);
    // The next whole frame, or nothing until more arrives.
    std::optional<Frame> next();
    // A length no frame can have was announced. What follows cannot be read, so the connection is of no use.
    bool isBroken() const { return m_broken; }
    void clear();

   private:
    QByteArray m_bytes;
    bool m_broken = false;
};

// Discord listens on the first free one of these.
inline constexpr int kEndpoints = 10;

// On Linux and macOS the folders to look in, in order, each once. `env` holds the environment variables that
// matter (kEndpointVariables). Covers Discord from a package, a Flatpak or a Snap, seen from outside
// or from inside Portal's own Flatpak or Snap.
QStringList endpointVariables();
QStringList endpointFolders(const QMap<QString, QString>& env);
// Every place Discord may listen on this PC right now, in the order to try them. On Windows the
// names of its pipes; elsewhere only the sockets that exist.
QStringList endpointsHere();

// How long to wait after this many tries in a row found no Discord: 5 seconds, doubling to 2 minutes.
qint64 retryDelayMs(int failures);

// Keeps the updates apart. The strictest limit Discord has published is one every 15 seconds.
class Pacer {
   public:
    static constexpr qint64 kGapMs = 15'000;

    // 0 when one may go out at `now`, else how long that takes. Any clock that only runs forward will do.
    qint64 waitMs(qint64 now) const;
    void sent(qint64 now) { m_last = now; }

   private:
    std::optional<qint64> m_last;
};

}  // namespace PortalDiscord

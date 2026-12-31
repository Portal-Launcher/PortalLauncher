// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QUuid>
#include <QtEndian>

#include <cstdint>
#include <optional>

// Walks through Minecraft's own data format without building anything from it. A world has millions of chunks and Portal
// wants a handful of values from each, so everything else is stepped over. Damaged data ends the walk: ok() is
// false from then on and every value is empty. It never reads outside of what it was given.
namespace WorldSpace {

class Nbt {
   public:
    enum Type : quint8 {
        End = 0,
        Byte = 1,
        Short = 2,
        Int = 3,
        Long = 4,
        Float = 5,
        Double = 6,
        ByteArray = 7,
        String = 8,
        List = 9,
        Compound = 10,
        IntArray = 11,
        LongArray = 12,
    };

    explicit Nbt(QByteArrayView bytes) : m_at(bytes.data()), m_end(bytes.data() + bytes.size()) {}

    bool ok() const { return m_ok; }

    // Steps into the one compound every file and chunk is.
    bool enterRoot()
    {
        const auto type = byte();
        if (type != Compound)
            return fail();
        text();
        return m_ok;
    }

    // In a compound: the next value's name and type, false at its end. Take or skip the value before asking again.
    bool next(Type* type, QByteArrayView* name)
    {
        const auto kind = static_cast<quint8>(byte());
        if (!m_ok || kind == End)
            return false;
        if (kind > LongArray)
            return fail();
        *type = static_cast<Type>(kind);
        *name = text();
        return m_ok;
    }

    qint8 byte() { return number<qint8>(); }
    // Any whole number, whatever its size.
    qint64 whole(Type type)
    {
        switch (type) {
            case Byte:
                return number<qint8>();
            case Short:
                return number<qint16>();
            case Int:
                return number<qint32>();
            case Long:
                return number<qint64>();
            default:
                skip(type);
                return 0;
        }
    }
    double real(Type type)
    {
        if (type == Float)
            return number<float>();
        if (type == Double)
            return number<double>();
        return static_cast<double>(whole(type));
    }
    QByteArrayView text()
    {
        const auto length = number<quint16>();
        return raw(length);
    }

    struct Longs {
        const char* data = nullptr;
        qsizetype count = 0;
        quint64 at(qsizetype i) const { return qFromBigEndian<quint64>(data + i * 8); }
    };
    Longs longs()
    {
        const qint64 count = number<qint32>();
        const QByteArrayView bytes = raw(count < 0 ? -1 : count * 8);
        return { bytes.data(), bytes.size() / 8 };
    }
    struct Ints {
        const char* data = nullptr;
        qsizetype count = 0;
        qint32 at(qsizetype i) const { return qFromBigEndian<qint32>(data + i * 4); }
    };
    Ints ints()
    {
        const qint64 count = number<qint32>();
        const QByteArrayView bytes = raw(count < 0 ? -1 : count * 4);
        return { bytes.data(), bytes.size() / 4 };
    }
    QByteArrayView bytes()
    {
        const qint64 count = number<qint32>();
        return raw(count);
    }
    // How many there are and of what; each is taken like a value of that type.
    qint32 list(Type* type)
    {
        const auto kind = static_cast<quint8>(byte());
        const auto count = number<qint32>();
        if (kind > LongArray || (kind == End && count > 0)) {
            fail();
            return 0;
        }
        *type = static_cast<Type>(kind);
        // Each thing takes a byte at least, so a wrong number cannot keep anybody busy for long.
        if (count > m_end - m_at) {
            fail();
            return 0;
        }
        return m_ok && count > 0 ? count : 0;
    }

    void skip(Type type, int depth = 0)
    {
        if (depth > 512) {
            fail();
            return;
        }
        switch (type) {
            case End:
                break;
            case Byte:
                raw(1);
                break;
            case Short:
                raw(2);
                break;
            case Int:
            case Float:
                raw(4);
                break;
            case Long:
            case Double:
                raw(8);
                break;
            case ByteArray:
                bytes();
                break;
            case String:
                text();
                break;
            case IntArray:
                ints();
                break;
            case LongArray:
                longs();
                break;
            case List: {
                Type of = End;
                const qint32 count = list(&of);
                for (qint32 i = 0; i < count && m_ok; i++)
                    skip(of, depth + 1);
                break;
            }
            case Compound: {
                Type of = End;
                QByteArrayView name;
                while (next(&of, &name))
                    skip(of, depth + 1);
                break;
            }
        }
    }

    // Where the walk is, to come back to it.
    const char* place() const { return m_at; }
    Nbt from(const char* place) const
    {
        Nbt other(QByteArrayView(place, m_end));
        return other;
    }

   private:
    bool fail()
    {
        m_ok = false;
        m_at = m_end;
        return false;
    }
    QByteArrayView raw(qint64 length)
    {
        if (length < 0 || length > m_end - m_at) {
            fail();
            return {};
        }
        const QByteArrayView out(m_at, length);
        m_at += length;
        return out;
    }
    template <typename T>
    T number()
    {
        if (static_cast<qint64>(sizeof(T)) > m_end - m_at) {
            fail();
            return T();
        }
        const T value = qFromBigEndian<T>(m_at);
        m_at += sizeof(T);
        return value;
    }

    const char* m_at;
    const char* m_end;
    bool m_ok = true;
};

// The bytes of a chunk as they lie in a region file (length, how it is packed, data), or a .dat file.
struct Unpacked {
    enum class State {
        Fine,
        Elsewhere,  // the chunk is in a file of its own, c.<x>.<z>.mcc
        Unknown,    // packed in a way Portal does not know. That is not damage.
        Damaged,
    };
    State state = State::Damaged;
    QByteArray bytes;
};
Unpacked unpackChunk(QByteArrayView stored);
// gzip or zlib. Nothing when it is broken, or gets longer than `most`: what it says of its own length counts for nothing.
std::optional<QByteArray> inflated(QByteArrayView from, qsizetype most);
// gzip, zlib or not packed at all.
std::optional<QByteArray> unpackDat(QByteArrayView stored);

// What a world says about itself.
struct LevelFacts {
    bool valid = false;
    QString name;
    qint64 seed = 0;
    // Ticks the world has lived, and when it was last open.
    qint64 time = 0;
    qint64 lastPlayed = 0;
    int dataVersion = 0;
    // "1.21.4"
    QString minecraft;
    int gameType = 0;
    bool hardcore = false;
    int spawnX = 0;
    int spawnZ = 0;
    // Where the one whose world it is stood when it was saved: the dimension by its id, empty where that is not known.
    QString playerDimension;
    double playerX = 0;
    double playerZ = 0;
    // Whose world it is, where their things are in a file of their own (since 26.1).
    QUuid player;
};
// Takes the place out of what a player carries: a file in playerdata.
void playerFrom(QByteArrayView file, LevelFacts* out);
LevelFacts readLevel(const QString& worldFolder);
// The same from the files' bytes. `gen` is data/minecraft/world_gen_settings.dat, where 26.1 keeps the seed.
LevelFacts levelFrom(QByteArrayView level, QByteArrayView gen = {});

}  // namespace WorldSpace

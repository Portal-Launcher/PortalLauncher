// SPDX-License-Identifier: GPL-3.0-only
#include "ClassFile.h"

#include <QtEndian>

#include <algorithm>

namespace LinkCheck {

namespace {

enum Tag : quint8 {
    Utf8 = 1,
    Integer = 3,
    Float = 4,
    Long = 5,
    Double = 6,
    Class = 7,
    String = 8,
    FieldOf = 9,
    MethodOf = 10,
    FaceMethodOf = 11,
    NameAndType = 12,
    Handle = 15,
    MethodType = 16,
    Dynamic = 17,
    InvokeDynamic = 18,
    Module = 19,
    Package = 20,
};

class Reader {
   public:
    explicit Reader(QByteArrayView bytes) : m_bytes(bytes) {}
    bool ok() const { return m_ok; }
    quint32 number(int size)
    {
        if (!m_ok || m_bytes.size() - m_at < size) {
            m_ok = false;
            return 0;
        }
        quint32 value = 0;
        for (int i = 0; i < size; i++)
            value = (value << 8) | static_cast<uchar>(m_bytes.at(m_at++));
        return value;
    }
    QByteArrayView raw(qsizetype size)
    {
        if (!m_ok || size > m_bytes.size() - m_at) {
            m_ok = false;
            return {};
        }
        const QByteArrayView out = m_bytes.sliced(m_at, size);
        m_at += size;
        return out;
    }

   private:
    QByteArrayView m_bytes;
    qsizetype m_at = 0;
    bool m_ok = true;
};

struct Entry {
    quint8 tag = 0;
    quint16 one = 0;
    quint16 two = 0;
    QByteArrayView text;
};

Mark carryOn(Mark mark, QByteArrayView text)
{
    for (const char c : text) {
        mark ^= static_cast<uchar>(c);
        mark *= 0x100000001b3ULL;
    }
    return mark;
}

constexpr Mark START = 0xcbf29ce484222325ULL;

}  // namespace

Mark markOf(QByteArrayView text)
{
    return carryOn(START, text);
}

Mark markOf(bool field, QByteArrayView name, QByteArrayView type)
{
    return carryOn(carryOn(carryOn(START, field ? QByteArrayView("f ") : QByteArrayView("m ")), name), type);
}

bool Shape::has(Mark member) const
{
    return std::binary_search(members.cbegin(), members.cend(), member);
}

bool readClass(QByteArrayView bytes, QByteArrayView* name, Shape* shape, const std::function<void(const Asked&)>& asks)
{
    Reader in(bytes);
    if (in.number(4) != 0xCAFEBABEU)
        return false;
    in.number(4);
    const quint32 count = in.number(2);
    // One list for each thread, used again from class to class.
    thread_local std::vector<Entry> pool;
    pool.assign(count, {});
    for (quint32 i = 1; i < count && in.ok(); i++) {
        Entry& entry = pool[i];
        entry.tag = static_cast<quint8>(in.number(1));
        switch (entry.tag) {
            case Utf8:
                entry.text = in.raw(in.number(2));
                break;
            case Class:
            case String:
            case MethodType:
            case Module:
            case Package:
                entry.one = static_cast<quint16>(in.number(2));
                break;
            case FieldOf:
            case MethodOf:
            case FaceMethodOf:
            case NameAndType:
            case Dynamic:
            case InvokeDynamic:
                entry.one = static_cast<quint16>(in.number(2));
                entry.two = static_cast<quint16>(in.number(2));
                break;
            case Integer:
            case Float:
                in.number(4);
                break;
            case Long:
            case Double:
                // These two take the place of two.
                in.raw(8);
                i++;
                break;
            case Handle:
                in.raw(3);
                break;
            default:
                return false;
        }
    }
    const auto text = [&](quint32 at) { return at < count && pool[at].tag == Utf8 ? pool[at].text : QByteArrayView(); };
    const auto classAt = [&](quint32 at) { return at < count && pool[at].tag == Class ? text(pool[at].one) : QByteArrayView(); };

    in.number(2);
    *name = classAt(in.number(2));
    const QByteArrayView above = classAt(in.number(2));
    shape->above = above.isEmpty() ? 0 : markOf(above);
    shape->faces.clear();
    shape->members.clear();
    const quint32 faces = in.number(2);
    for (quint32 i = 0; i < faces && in.ok(); i++)
        shape->faces.push_back(markOf(classAt(in.number(2))));
    for (const bool field : { true, false }) {
        const quint32 members = in.number(2);
        for (quint32 i = 0; i < members && in.ok(); i++) {
            in.number(2);
            const QByteArrayView called = text(in.number(2));
            const QByteArrayView type = text(in.number(2));
            shape->members.push_back(markOf(field, called, type));
            const quint32 extras = in.number(2);
            for (quint32 e = 0; e < extras && in.ok(); e++) {
                in.number(2);
                in.raw(in.number(4));
            }
        }
    }
    if (!in.ok() || name->isEmpty())
        return false;
    std::sort(shape->members.begin(), shape->members.end());
    if (!asks)
        return true;
    for (const Entry& entry : pool) {
        if (entry.tag != FieldOf && entry.tag != MethodOf && entry.tag != FaceMethodOf)
            continue;
        const QByteArrayView owner = classAt(entry.one);
        if (owner.isEmpty() || owner.startsWith('[') || entry.two >= count || pool[entry.two].tag != NameAndType)
            continue;
        asks({ owner, text(pool[entry.two].one), text(pool[entry.two].two), entry.tag == FieldOf });
    }
    return true;
}

}  // namespace LinkCheck

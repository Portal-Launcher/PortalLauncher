// SPDX-License-Identifier: GPL-3.0-only
#include "NbtTree.h"

#include <QtEndian>

#include <algorithm>

namespace ModKeep {

namespace {

constexpr int DEEPEST = 512;

int sizeOf(Type type)
{
    switch (type) {
        case Type::Byte:
            return 1;
        case Type::Short:
            return 2;
        case Type::Int:
        case Type::Float:
            return 4;
        case Type::Long:
        case Type::Double:
            return 8;
        default:
            return 0;
    }
}

// How long one thing in an array is.
int stepOf(Type type)
{
    return type == Type::ByteArray ? 1 : type == Type::IntArray ? 4 : 8;
}

template <typename T>
void put(QByteArray* out, T value)
{
    char bytes[sizeof(T)];
    qToBigEndian<T>(value, bytes);
    out->append(bytes, sizeof(T));
}

class Reader {
   public:
    explicit Reader(QByteArrayView bytes) : m_bytes(bytes) {}
    bool ok = true;

    QByteArrayView take(qint64 size)
    {
        if (!ok || size < 0 || size > m_bytes.size() - m_at) {
            ok = false;
            return {};
        }
        const QByteArrayView out = m_bytes.sliced(m_at, size);
        m_at += size;
        return out;
    }
    template <typename T>
    T number()
    {
        const QByteArrayView bytes = take(sizeof(T));
        return ok ? qFromBigEndian<T>(bytes.data()) : T();
    }
    QByteArray text() { return take(number<quint16>()).toByteArray(); }
    Type kind()
    {
        const auto type = number<quint8>();
        if (type > Type::LongArray)
            ok = false;
        return ok ? static_cast<Type>(type) : Type::End;
    }

    void value(Tag* tag, int depth)
    {
        if (depth > DEEPEST)
            ok = false;
        if (!ok)
            return;
        switch (tag->type) {
            case Type::End:
                break;
            case Type::String:
                tag->raw = text();
                break;
            case Type::ByteArray:
            case Type::IntArray:
            case Type::LongArray:
                tag->raw = take(static_cast<qint64>(number<qint32>()) * stepOf(tag->type)).toByteArray();
                break;
            case Type::List: {
                tag->of = kind();
                const auto count = number<qint32>();
                // Each takes a byte at least: a wrong number does not get to fill the memory.
                if (count > m_bytes.size() - m_at || (tag->of == Type::End && count > 0)) {
                    ok = false;
                    return;
                }
                tag->items.reserve(static_cast<size_t>(std::max(0, count)));
                for (qint32 i = 0; i < count && ok; i++) {
                    Tag item;
                    item.type = tag->of;
                    value(&item, depth + 1);
                    tag->items.push_back(std::move(item));
                }
                break;
            }
            case Type::Compound:
                while (ok) {
                    Tag field;
                    field.type = kind();
                    if (!ok || field.type == Type::End)
                        return;
                    QByteArray name = text();
                    value(&field, depth + 1);
                    tag->fields.emplace_back(std::move(name), std::move(field));
                }
                break;
            default:
                tag->raw = take(sizeOf(tag->type)).toByteArray();
        }
    }

   private:
    QByteArrayView m_bytes;
    qsizetype m_at = 0;
};

void putText(QByteArray* out, const QByteArray& text)
{
    put<quint16>(out, static_cast<quint16>(text.size()));
    out->append(text);
}

void write(QByteArray* out, const Tag& tag)
{
    switch (tag.type) {
        case Type::String:
            putText(out, tag.raw);
            break;
        case Type::ByteArray:
        case Type::IntArray:
        case Type::LongArray:
            put<qint32>(out, static_cast<qint32>(tag.raw.size() / stepOf(tag.type)));
            out->append(tag.raw);
            break;
        case Type::List:
            out->append(static_cast<char>(tag.of));
            put<qint32>(out, static_cast<qint32>(tag.items.size()));
            for (const Tag& item : tag.items)
                write(out, item);
            break;
        case Type::Compound:
            for (const auto& [name, field] : tag.fields) {
                out->append(static_cast<char>(field.type));
                putText(out, name);
                write(out, field);
            }
            out->append('\0');
            break;
        default:
            out->append(tag.raw);
    }
}

}  // namespace

Tag Tag::compound()
{
    Tag tag;
    tag.type = Type::Compound;
    return tag;
}

Tag Tag::list(Type of)
{
    Tag tag;
    tag.type = Type::List;
    tag.of = of;
    return tag;
}

Tag Tag::text(const QByteArray& value)
{
    Tag tag;
    tag.type = Type::String;
    tag.raw = value;
    return tag;
}

Tag Tag::integer(qint32 value)
{
    Tag tag;
    tag.type = Type::Int;
    put<qint32>(&tag.raw, value);
    return tag;
}

Tag Tag::byte(qint8 value)
{
    Tag tag;
    tag.type = Type::Byte;
    tag.raw = QByteArray(1, static_cast<char>(value));
    return tag;
}

const Tag* Tag::find(QByteArrayView name) const
{
    const auto it = std::find_if(fields.cbegin(), fields.cend(), [name](const auto& field) { return QByteArrayView(field.first) == name; });
    return it == fields.cend() ? nullptr : &it->second;
}

Tag* Tag::find(QByteArrayView name)
{
    const auto it = std::find_if(fields.begin(), fields.end(), [name](const auto& field) { return QByteArrayView(field.first) == name; });
    return it == fields.end() ? nullptr : &it->second;
}

Tag& Tag::at(const QByteArray& name, Type wanted)
{
    if (Tag* there = find(name); there && there->type == wanted)
        return *there;
    Tag made;
    made.type = wanted;
    set(name, std::move(made));
    return *find(name);
}

void Tag::set(const QByteArray& name, Tag value)
{
    if (Tag* there = find(name))
        *there = std::move(value);
    else
        fields.emplace_back(name, std::move(value));
}

void Tag::remove(QByteArrayView name)
{
    std::erase_if(fields, [name](const auto& field) { return QByteArrayView(field.first) == name; });
}

qint64 Tag::number() const
{
    switch (type) {
        case Type::Byte:
            return static_cast<qint8>(raw.at(0));
        case Type::Short:
            return qFromBigEndian<qint16>(raw.constData());
        case Type::Int:
            return qFromBigEndian<qint32>(raw.constData());
        case Type::Long:
            return qFromBigEndian<qint64>(raw.constData());
        default:
            return 0;
    }
}

qint64 Tag::numberAt(QByteArrayView name, qint64 otherwise) const
{
    const Tag* tag = find(name);
    return tag && tag->isNumber() ? tag->number() : otherwise;
}

QByteArray Tag::textAt(QByteArrayView name) const
{
    const Tag* tag = find(name);
    return tag && tag->isText() ? tag->raw : QByteArray();
}

std::optional<Tag> readTree(QByteArrayView bytes, QByteArray* name)
{
    Reader in(bytes);
    Tag root;
    root.type = in.kind();
    if (root.type != Type::Compound)
        return std::nullopt;
    const QByteArray called = in.text();
    in.value(&root, 0);
    if (!in.ok)
        return std::nullopt;
    if (name)
        *name = called;
    return root;
}

QByteArray writeTree(const Tag& root, const QByteArray& name)
{
    QByteArray out;
    out.append(static_cast<char>(Type::Compound));
    putText(&out, name);
    write(&out, root);
    return out;
}

}  // namespace ModKeep

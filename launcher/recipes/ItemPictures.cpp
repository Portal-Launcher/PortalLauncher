// SPDX-License-Identifier: GPL-3.0-only
#include "ItemPictures.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMatrix4x4>
#include <QPainter>
#include <QPolygonF>
#include <QVector3D>
#include <QtEndian>

#include <zlib.h>

#include <algorithm>
#include <array>

namespace Recipes {

namespace {

constexpr int PARENTS = 16;
constexpr qint64 LARGEST = 16 * 1024 * 1024;

quint32 two(const QByteArray& bytes, qsizetype at)
{
    return qFromLittleEndian<quint16>(bytes.constData() + at);
}
quint32 four(const QByteArray& bytes, qsizetype at)
{
    return qFromLittleEndian<quint32>(bytes.constData() + at);
}

// "block/stone" is the game's own.
std::pair<QByteArray, QByteArray> split(const QByteArray& id)
{
    const qsizetype colon = id.indexOf(':');
    return colon < 0 ? std::pair(QByteArray("minecraft"), id) : std::pair(id.first(colon), id.sliced(colon + 1));
}

// What grows is grey in its texture and coloured by the land. In the hand it has the colour of a plains biome.
QColor tintOf(const QByteArray& item, int index)
{
    if (item == "~minecraft:water" || (item == "minecraft:potion" && index == 0))
        return QColor(0x3f, 0x76, 0xe4);
    if (item.startsWith("minecraft:leather_") && index == 0 && item != "minecraft:leather_horse_armor")
        return QColor(0xa0, 0x65, 0x40);
    if (index < 0 || !item.startsWith("minecraft:"))
        return {};
    if (item.endsWith("_leaves") || item == "minecraft:vine") {
        if (item == "minecraft:birch_leaves")
            return QColor(0x80, 0xa7, 0x55);
        if (item == "minecraft:spruce_leaves")
            return QColor(0x61, 0x99, 0x61);
        if (item == "minecraft:cherry_leaves" || item.contains("azalea") || item.contains("pale_oak"))
            return {};
        return QColor(0x48, 0xb5, 0x18);
    }
    static const QList<QByteArray> GRASS{ "minecraft:grass_block", "minecraft:short_grass", "minecraft:grass", "minecraft:tall_grass", "minecraft:fern", "minecraft:large_fern", "minecraft:sugar_cane" };
    if (GRASS.contains(item))
        return QColor(0x7c, 0xbd, 0x6b);
    return item == "minecraft:lily_pad" ? QColor(0x71, 0xc3, 0x5c) : QColor();
}

QImage tinted(QImage image, const QColor& tint)
{
    if (!tint.isValid())
        return image;
    for (int y = 0; y < image.height(); y++) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); x++)
            line[x] = qRgba(qRed(line[x]) * tint.red() / 255, qGreen(line[x]) * tint.green() / 255, qBlue(line[x]) * tint.blue() / 255, qAlpha(line[x]));
    }
    return image;
}

QVector3D vectorOf(const QJsonValue& value, const QVector3D& otherwise = {})
{
    const QJsonArray numbers = value.toArray();
    if (numbers.size() != 3)
        return otherwise;
    return { static_cast<float>(numbers.at(0).toDouble()), static_cast<float>(numbers.at(1).toDouble()), static_cast<float>(numbers.at(2).toDouble()) };
}

}  // namespace

// The files of one jar. It is only open while something is read, so a mod can be replaced while the page is there.
class ItemPictures::Jar {
   public:
    explicit Jar(Part part) : m_part(std::move(part)) {}

    QByteArray read(const QByteArray& path)
    {
        const QMutexLocker locked(&m_lock);
        if (m_folder < 0)
            m_folder = QFileInfo(m_part.file).isDir() ? 1 : 0;
        if (m_folder == 1) {
            QFile file(m_part.file + QLatin1Char('/') + QString::fromUtf8(path));
            return file.size() < LARGEST && file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        }
        if (!m_inner.isEmpty()) {
            QBuffer buffer(&m_inner);
            buffer.open(QIODevice::ReadOnly);
            return entry(&buffer, m_list, path);
        }
        // A modpack has hundreds of jars with something of the game's own, and most are asked in vain.
        if (m_size >= 0 && !m_list.contains(path))
            return {};
        QFile file(m_part.file);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        // Changed since: its places are not where they were.
        if (m_size != file.size()) {
            m_size = file.size();
            m_list = list(&file, m_part.inner.isEmpty());
            if (!m_part.inner.isEmpty()) {
                QByteArray inside;
                const QStringList steps = m_part.inner.split(QLatin1Char('!'));
                for (qsizetype i = 0; i < steps.size(); i++) {
                    QBuffer buffer(&inside);
                    QIODevice* from = &file;
                    if (i > 0) {
                        buffer.open(QIODevice::ReadOnly);
                        from = &buffer;
                    }
                    const QByteArray next = entry(from, list(from, false), steps.at(i).toUtf8(), 256 * 1024 * 1024);
                    buffer.close();
                    inside = next;
                }
                m_inner = inside;
                QBuffer buffer(&m_inner);
                buffer.open(QIODevice::ReadOnly);
                m_list = list(&buffer, true);
                return entry(&buffer, m_list, path);
            }
        }
        return entry(&file, m_list, path);
    }

   private:
    struct Place {
        qint64 at = 0;
        quint32 packed = 0;
        quint32 size = 0;
        quint16 how = 0;
    };

    static QHash<QByteArray, Place> list(QIODevice* from, bool picturesOnly)
    {
        QHash<QByteArray, Place> out;
        const qint64 whole = from->size();
        from->seek(std::max<qint64>(0, whole - 65557));
        const QByteArray tail = from->readAll();
        const qsizetype end = tail.lastIndexOf("PK\x05\x06");
        if (end < 0 || end + 22 > tail.size() || !from->seek(four(tail, end + 16)))
            return out;
        const QByteArray names = from->read(std::min<qint64>(four(tail, end + 12), 64 * 1024 * 1024));
        for (qsizetype at = 0; at + 46 <= names.size() && four(names, at) == 0x02014b50U;) {
            const qsizetype size = two(names, at + 28);
            if (at + 46 + size > names.size())
                break;
            const QByteArrayView name = QByteArrayView(names).sliced(at + 46, size);
            if (!picturesOnly || (name.startsWith("assets/") && (name.endsWith(".png") || name.endsWith(".json"))))
                out.insert(name.toByteArray(), { four(names, at + 42), four(names, at + 20), four(names, at + 24), static_cast<quint16>(two(names, at + 10)) });
            at += 46 + size + two(names, at + 30) + two(names, at + 32);
        }
        return out;
    }

    static QByteArray entry(QIODevice* from, const QHash<QByteArray, Place>& places, const QByteArray& path, qint64 most = LARGEST)
    {
        const auto place = places.constFind(path);
        if (place == places.cend() || place->size > most || place->packed > most || !from->seek(place->at))
            return {};
        const QByteArray head = from->read(30);
        if (head.size() != 30 || !from->seek(place->at + 30 + two(head, 26) + two(head, 28)))
            return {};
        QByteArray packed = from->read(place->packed);
        if (place->how == 0)
            return packed;
        if (place->how != 8)
            return {};
        QByteArray out(place->size, Qt::Uninitialized);
        z_stream stream{};
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
            return {};
        stream.next_in = reinterpret_cast<Bytef*>(packed.data());
        stream.avail_in = static_cast<uInt>(packed.size());
        stream.next_out = reinterpret_cast<Bytef*>(out.data());
        stream.avail_out = place->size;
        const int result = inflate(&stream, Z_FINISH);
        inflateEnd(&stream);
        return result == Z_STREAM_END && stream.total_out == place->size ? out : QByteArray();
    }

    Part m_part;
    QMutex m_lock;
    int m_folder = -1;
    qint64 m_size = -1;
    QHash<QByteArray, Place> m_list;
    QByteArray m_inner;
};

ItemPictures::ItemPictures(const QList<Part>& parts)
{
    for (const Part& part : parts) {
        const auto jar = std::make_shared<Jar>(part);
        for (const QByteArray& space : part.assets)
            m_jars[space].append(jar);
    }
}

ItemPictures::~ItemPictures() = default;

// `path` is below assets/.
QByteArray ItemPictures::file(const QByteArray& path)
{
    const QList<std::shared_ptr<Jar>> jars = m_jars.value(path.first(std::max<qsizetype>(0, path.indexOf('/'))));
    for (auto jar = jars.crbegin(); jar != jars.crend(); ++jar) {
        const QByteArray bytes = (*jar)->read("assets/" + path);
        if (!bytes.isEmpty())
            return bytes;
    }
    return {};
}

QJsonObject ItemPictures::json(const QByteArray& path)
{
    {
        const QMutexLocker locked(&m_lock);
        if (const auto known = m_models.constFind(path); known != m_models.cend())
            return *known;
    }
    const QJsonObject out = QJsonDocument::fromJson(file(path)).object();
    const QMutexLocker locked(&m_lock);
    m_models.insert(path, out);
    return out;
}

QImage ItemPictures::texture(const QByteArray& id)
{
    const auto [space, path] = split(id);
    QImage image = QImage::fromData(file(space + "/textures/" + path + ".png"), "PNG");
    // The pictures of one that moves are below each other.
    if (image.height() > image.width() && image.width() > 0 && image.height() % image.width() == 0)
        image = image.copy(0, 0, image.width(), image.width());
    return image.isNull() ? image : image.convertToFormat(QImage::Format_ARGB32);
}

bool ItemPictures::model(const QByteArray& first, Model* out)
{
    QByteArray id = first;
    for (int i = 0; i < PARENTS && !id.isEmpty(); i++) {
        if (id.startsWith("builtin/") || id.startsWith("minecraft:builtin/")) {
            out->flat = id.endsWith("/generated");
            return i > 0;
        }
        const auto [space, path] = split(id);
        const QJsonObject model = json(space + "/models/" + path + ".json");
        if (model.isEmpty())
            return i > 0;
        const QJsonObject textures = model.value(QLatin1String("textures")).toObject();
        for (auto it = textures.begin(); it != textures.end(); ++it) {
            if (!out->textures.contains(it.key()))
                out->textures.insert(it.key(), it->isObject() ? it->toObject().value(QLatin1String("sprite")) : QJsonValue(*it));
        }
        if (out->elements.isEmpty())
            out->elements = model.value(QLatin1String("elements")).toArray();
        if (out->gui.isEmpty())
            out->gui = model.value(QLatin1String("display")).toObject().value(QLatin1String("gui")).toObject();
        id = model.value(QLatin1String("parent")).toString().toUtf8();
    }
    return true;
}

// Since 1.21.4 another file says which model an item has, sometimes by what it is used for. This is the one at rest.
QByteArray ItemPictures::itemModel(const QByteArray& item)
{
    const auto [space, path] = split(item);
    QJsonValue at = json(space + "/items/" + path + ".json").value(QLatin1String("model"));
    for (int i = 0; i < PARENTS && at.isObject(); i++) {
        const QJsonObject model = at.toObject();
        if (const QJsonValue name = model.value(QLatin1String("model")); name.isString())
            return name.toString().toUtf8();
        at = {};
        for (const char* key : { "model", "on_false", "fallback" }) {
            if (model.value(QLatin1String(key)).isObject()) {
                at = model.value(QLatin1String(key));
                break;
            }
        }
        if (!at.isObject()) {
            const QJsonValue one = model.contains(QLatin1String("models")) ? model.value(QLatin1String("models")).toArray().first() : model.value(QLatin1String("cases")).toArray().first().toObject().value(QLatin1String("model"));
            at = one;
        }
        if (!at.isObject() && model.value(QLatin1String("base")).isString())
            return model.value(QLatin1String("base")).toString().toUtf8();
    }
    return space + ":item/" + path;
}

namespace {

// "#side" to the texture it stands for in the end.
QByteArray looked(const QJsonObject& textures, QString name)
{
    for (int i = 0; i < PARENTS && name.startsWith(QLatin1Char('#')); i++)
        name = textures.value(name.sliced(1)).toString();
    return name.startsWith(QLatin1Char('#')) ? QByteArray() : name.toUtf8();
}

QImage canvas(int side)
{
    QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    return out;
}

}  // namespace

namespace {

// Chests are drawn by the game's code, and they are in too many recipes to go without a picture. The sides that are seen
// of one, with their places in its texture, where everything beside the lid is upside down.
constexpr char CHEST[] = R"([
    {"from":[1,0,1],"to":[15,10,15],"faces":{"south":{"uv":[10.5,10.75,14,8.25],"texture":"#chest"},"west":{"uv":[0,10.75,3.5,8.25],"texture":"#chest"}}},
    {"from":[1,9,1],"to":[15,14,15],"faces":{"up":{"uv":[7,0,10.5,3.5],"texture":"#chest"},"south":{"uv":[10.5,4.75,14,3.5],"texture":"#chest"},"west":{"uv":[0,4.75,3.5,3.5],"texture":"#chest"}}},
    {"from":[7,7,15],"to":[9,11,16],"faces":{"up":{"uv":[0.75,0,1.25,0.25],"texture":"#chest"},"south":{"uv":[1,1.25,1.5,0.25],"texture":"#chest"},"west":{"uv":[0,1.25,0.25,0.25],"texture":"#chest"}}}
])";

QByteArray chestTexture(const QByteArray& item)
{
    static const QHash<QByteArray, QByteArray> CHESTS{ { "minecraft:chest", "entity/chest/normal" }, { "minecraft:trapped_chest", "entity/chest/trapped" }, { "minecraft:ender_chest", "entity/chest/ender" } };
    return CHESTS.value(item);
}

}  // namespace

QImage ItemPictures::flat(const QByteArray& item, const Model& model, int side)
{
    QImage out = canvas(side);
    QPainter painter(&out);
    bool any = false;
    for (int layer = 0; layer < 8; layer++) {
        const QString key = QStringLiteral("layer%1").arg(layer);
        if (!model.textures.contains(key))
            break;
        const QImage image = texture(looked(model.textures, QLatin1Char('#') + key));
        if (image.isNull())
            continue;
        painter.drawImage(out.rect(), tinted(image, tintOf(item, layer)));
        any = true;
    }
    return any ? out : QImage();
}

QImage ItemPictures::solid(const QByteArray& item, const Model& model, int side)
{
    struct Face {
        float depth = 0;
        QPolygonF corners;
        QPolygonF from;
        QImage image;
        float light = 1;
    };
    QList<Face> faces;

    const QVector3D turn = vectorOf(model.gui.value(QLatin1String("rotation")));
    const QVector3D moved = vectorOf(model.gui.value(QLatin1String("translation")));
    const QVector3D scale = vectorOf(model.gui.value(QLatin1String("scale")), { 1, 1, 1 });
    QMatrix4x4 view;
    view.translate(moved);
    view.rotate(turn.x(), 1, 0, 0);
    view.rotate(turn.y(), 0, 1, 0);
    view.rotate(turn.z(), 0, 0, 1);
    view.scale(scale);
    view.translate(-8, -8, -8);

    QHash<QByteArray, QImage> images;
    const float unit = static_cast<float>(side) / 16.0F;
    for (const QJsonValue& value : model.elements) {
        const QJsonObject element = value.toObject();
        const QVector3D a = vectorOf(element.value(QLatin1String("from")));
        const QVector3D b = vectorOf(element.value(QLatin1String("to")));
        QMatrix4x4 own = view;
        if (const QJsonObject rotation = element.value(QLatin1String("rotation")).toObject(); !rotation.isEmpty()) {
            const QVector3D origin = vectorOf(rotation.value(QLatin1String("origin")));
            const QString axis = rotation.value(QLatin1String("axis")).toString();
            own.translate(origin);
            own.rotate(static_cast<float>(rotation.value(QLatin1String("angle")).toDouble()), axis == QLatin1String("x") ? 1 : 0, axis == QLatin1String("y") ? 1 : 0, axis == QLatin1String("z") ? 1 : 0);
            own.translate(-origin);
        }
        const QJsonObject sides = element.value(QLatin1String("faces")).toObject();
        for (auto it = sides.begin(); it != sides.end(); ++it) {
            const QJsonObject face = it->toObject();
            // From the top left of the texture, clockwise, and where it is when the file doesn't say.
            std::array<QVector3D, 4> corners;
            std::array<float, 4> uv{};
            if (it.key() == QLatin1String("up")) {
                corners = { QVector3D(a.x(), b.y(), a.z()), { b.x(), b.y(), a.z() }, { b.x(), b.y(), b.z() }, { a.x(), b.y(), b.z() } };
                uv = { a.x(), a.z(), b.x(), b.z() };
            } else if (it.key() == QLatin1String("down")) {
                corners = { QVector3D(a.x(), a.y(), b.z()), { b.x(), a.y(), b.z() }, { b.x(), a.y(), a.z() }, { a.x(), a.y(), a.z() } };
                uv = { a.x(), 16 - b.z(), b.x(), 16 - a.z() };
            } else if (it.key() == QLatin1String("north")) {
                corners = { QVector3D(b.x(), b.y(), a.z()), { a.x(), b.y(), a.z() }, { a.x(), a.y(), a.z() }, { b.x(), a.y(), a.z() } };
                uv = { 16 - b.x(), 16 - b.y(), 16 - a.x(), 16 - a.y() };
            } else if (it.key() == QLatin1String("south")) {
                corners = { QVector3D(a.x(), b.y(), b.z()), { b.x(), b.y(), b.z() }, { b.x(), a.y(), b.z() }, { a.x(), a.y(), b.z() } };
                uv = { a.x(), 16 - b.y(), b.x(), 16 - a.y() };
            } else if (it.key() == QLatin1String("west")) {
                corners = { QVector3D(a.x(), b.y(), a.z()), { a.x(), b.y(), b.z() }, { a.x(), a.y(), b.z() }, { a.x(), a.y(), a.z() } };
                uv = { a.z(), 16 - b.y(), b.z(), 16 - a.y() };
            } else {
                corners = { QVector3D(b.x(), b.y(), b.z()), { b.x(), b.y(), a.z() }, { b.x(), a.y(), a.z() }, { b.x(), a.y(), b.z() } };
                uv = { 16 - b.z(), 16 - b.y(), 16 - a.z(), 16 - a.y() };
            }
            if (const QJsonArray said = face.value(QLatin1String("uv")).toArray(); said.size() == 4) {
                for (size_t i = 0; i < 4; i++)
                    uv[i] = static_cast<float>(said.at(static_cast<qsizetype>(i)).toDouble());
            }
            for (QVector3D& corner : corners)
                corner = own.map(corner);
            // Turned away from whoever looks.
            const QVector3D back = QVector3D::crossProduct(corners[1] - corners[0], corners[3] - corners[0]);
            if (back.z() >= -0.0001F)
                continue;
            // The light comes from above and from the left.
            const float light = it.key() == QLatin1String("up") ? 1 : it.key() == QLatin1String("down") ? 0.5F : back.x() > 0 ? 0.8F : 0.6F;

            const QByteArray name = looked(model.textures, face.value(QLatin1String("texture")).toString());
            if (name.isEmpty())
                continue;
            if (!images.contains(name))
                images.insert(name, texture(name));
            const QImage image = images.value(name);
            if (image.isNull())
                continue;
            Face out;
            const float w = static_cast<float>(image.width()) / 16.0F;
            const float h = static_cast<float>(image.height()) / 16.0F;
            out.from = QPolygonF{ { uv[0] * w, uv[1] * h }, { uv[2] * w, uv[1] * h }, { uv[2] * w, uv[3] * h }, { uv[0] * w, uv[3] * h } };
            // The texture turned on its face, in quarters.
            const int quarters = ((face.value(QLatin1String("rotation")).toInt() / 90) % 4 + 4) % 4;
            for (int i = 0; i < quarters; i++)
                out.from.prepend(out.from.takeLast());
            for (const QVector3D& corner : corners) {
                out.corners.append(QPointF((corner.x() + 8) * unit, (8 - corner.y()) * unit));
                out.depth += corner.z() / 4;
            }
            const QJsonValue tint = face.value(QLatin1String("tintindex"));
            out.image = tint.isDouble() ? tinted(image, tintOf(item, tint.toInt())) : image;
            out.light = light;
            faces.append(out);
        }
    }
    if (faces.isEmpty())
        return {};
    std::stable_sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) { return a.depth < b.depth; });

    // Drawn twice as big and made smaller, which is what keeps the edges clean.
    QImage out = canvas(side * 2);
    QPainter painter(&out);
    for (const Face& face : std::as_const(faces)) {
        QTransform to;
        if (!QTransform::quadToQuad(face.from, face.corners, to))
            continue;
        QImage image = face.image;
        if (face.light < 1)
            image = tinted(image, QColor::fromRgbF(face.light, face.light, face.light));
        painter.setTransform(to * QTransform::fromScale(2, 2));
        // Only the part of the texture that is on this face.
        const QRectF part = face.from.boundingRect();
        painter.drawImage(part, image, part);
    }
    painter.end();
    return out.scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QImage ItemPictures::fluid(const QByteArray& thing, int side)
{
    const auto [space, path] = split(thing.sliced(1));
    const QByteArray name = path.startsWith("flowing_") ? path.sliced(8) : path;
    for (const QByteArray& place : { "block/" + name + "_still", "fluid/" + name + "_still", "block/fluid/" + name + "_still", "block/fluids/" + name + "_still", "fluid/" + name, "block/" + name }) {
        const QImage image = texture(space + ':' + place);
        if (image.isNull())
            continue;
        QImage out = canvas(side);
        QPainter painter(&out);
        painter.drawImage(out.rect(), tinted(image, tintOf(thing, 0)));
        return out;
    }
    return {};
}

QImage ItemPictures::picture(const QByteArray& thing, int side)
{
    if (side <= 0 || side > 512 || thing.contains('#'))
        return {};
    if (thing.startsWith('~'))
        return fluid(thing, side);
    Model of;
    if (model(itemModel(thing), &of)) {
        QImage out;
        if (of.flat || (of.elements.isEmpty() && of.textures.contains(QLatin1String("layer0"))))
            out = flat(thing, of, side);
        else if (!of.elements.isEmpty())
            out = solid(thing, of, side);
        if (!out.isNull())
            return out;
    }
    if (const QByteArray chest = chestTexture(thing); !chest.isEmpty()) {
        of.elements = QJsonDocument::fromJson(CHEST).array();
        of.textures = { { QStringLiteral("chest"), QString::fromLatin1(chest) } };
        of.gui = { { QStringLiteral("rotation"), QJsonArray{ 30, 45, 0 } }, { QStringLiteral("scale"), QJsonArray{ 0.625, 0.625, 0.625 } } };
        if (const QImage out = solid(thing, of, side); !out.isNull())
            return out;
    }
    // A model only the mod itself can read. Many of those still have a texture by the item's name.
    const auto [space, path] = split(thing);
    for (const QByteArray& place : { "item/" + path, "block/" + path }) {
        const QImage image = texture(space + ':' + place);
        if (image.isNull())
            continue;
        QImage out = canvas(side);
        QPainter painter(&out);
        painter.drawImage(out.rect(), image);
        return out;
    }
    return {};
}

}  // namespace Recipes

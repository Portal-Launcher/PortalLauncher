// SPDX-License-Identifier: GPL-3.0-only
#include "HelpNotes.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace PortalSocial {

namespace {

struct Words {
    Q_DECLARE_TR_FUNCTIONS(HelpNotes)
};

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

// A file of the game folder, and nothing outside it.
bool inside(const QString& rel)
{
    return !rel.isEmpty() && rel.size() < 400 && QDir::isRelativePath(rel) && !rel.contains(QLatin1Char('\\')) && !rel.contains(QLatin1Char(':')) && !rel.startsWith(QLatin1Char('/')) &&
           !rel.split(QLatin1Char('/')).contains(str(".."));
}

bool fits(const HelpFix& fix, const QJsonObject& was)
{
    const auto text = [&was](const char* key) { return was.value(str(key)).isString() && was.value(str(key)).toString().size() < 2000; };
    if (fix.what == QLatin1String("memory"))
        return was.value(str("mb")).toInt() > 0 && was.value(str("to")).toInt() > 0;
    if (fix.what == QLatin1String("java"))
        return text("path");
    if (fix.what == QLatin1String("render") || fix.what == QLatin1String("simulation"))
        return text("value");
    if (fix.what == QLatin1String("shader"))
        return text("value") && (was.value(str("file")).toString() == QLatin1String("config/iris.properties") || was.value(str("file")).toString() == QLatin1String("optionsshaders.txt"));
    if (fix.what == QLatin1String("off"))
        return inside(was.value(str("rel")).toString());
    if (fix.what == QLatin1String("pack")) {
        const QJsonArray changes = was.value(str("changes")).toArray();
        const QJsonArray off = was.value(str("off")).toArray();
        return std::all_of(changes.cbegin(), changes.cend(), [](const QJsonValue& one) { return PackChange::read(one.toObject()).has_value(); }) &&
               std::all_of(off.cbegin(), off.cend(), [](const QJsonValue& one) { return inside(one.toString()); });
    }
    return fix.what == QLatin1String("chip");
}

}  // namespace

QJsonObject HelpChange::json() const
{
    return { { str("key"), key }, { str("by"), by }, { str("at"), at }, { str("fix"), fix.json() }, { str("was"), was } };
}

std::optional<HelpChange> HelpChange::read(const QJsonObject& from)
{
    static const QRegularExpression word(QStringLiteral("^[A-Za-z0-9_-]{4,64}/\\d{1,2}$"));
    HelpChange out;
    out.key = from.value(str("key")).toString();
    out.by = from.value(str("by")).toString().left(40);
    out.at = from.value(str("at")).toDouble();
    out.was = from.value(str("was")).toObject();
    const QList<HelpFix> fix = HelpFix::read({ from.value(str("fix")) });
    if (fix.isEmpty() || !word.match(out.key).hasMatch() || !fits(fix.constFirst(), out.was))
        return std::nullopt;
    out.fix = fix.constFirst();
    return out;
}

HelpNotes::HelpNotes(const QString& instanceRoot) : m_root(instanceRoot)
{
    if (m_root.isEmpty())
        return;
    QFile file(path(m_root));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024)
        return;
    for (const QJsonValue& one : QJsonDocument::fromJson(file.readAll()).object().value(str("changes")).toArray()) {
        if (const auto change = HelpChange::read(one.toObject()); change && m_all.size() < Kept)
            m_all.append(*change);
    }
}

QString HelpNotes::path(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("portal-help-undo.json"));
}

void HelpNotes::forget(const QString& instanceRoot)
{
    (void)QFile::remove(path(instanceRoot));
}

const HelpChange* HelpNotes::find(const QString& key) const
{
    const auto it = std::find_if(m_all.cbegin(), m_all.cend(), [&](const HelpChange& one) { return one.key == key; });
    return it == m_all.cend() ? nullptr : &*it;
}

bool HelpNotes::add(const HelpChange& change)
{
    // One that could not be read again would be a promise nobody keeps.
    if (!HelpChange::read(change.json()))
        return false;
    const QList<HelpChange> before = m_all;
    m_all.removeIf([&](const HelpChange& one) { return one.key == change.key; });
    m_all.append(change);
    if (m_all.size() > Kept)
        m_all = m_all.last(Kept);
    if (write())
        return true;
    m_all = before;
    return false;
}

bool HelpNotes::take(const QString& key)
{
    const QList<HelpChange> before = m_all;
    if (m_all.removeIf([&](const HelpChange& one) { return one.key == key; }) == 0)
        return true;
    if (write())
        return true;
    m_all = before;
    return false;
}

bool HelpNotes::write() const
{
    if (m_root.isEmpty())
        return false;
    if (m_all.isEmpty())
        return !QFile::exists(path(m_root)) || QFile::remove(path(m_root));
    QJsonArray list;
    for (const HelpChange& one : m_all)
        list.append(one.json());
    QSaveFile file(path(m_root));
    const QByteArray bytes = QJsonDocument(QJsonObject{ { str("changes"), list } }).toJson(QJsonDocument::Compact);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

Swapped swapValue(const QString& path, Sync::OptionsDocument::Syntax syntax, const QString& key, const QString& to, const std::optional<QString>& only)
{
    Swapped out;
    const QString name = path.section(QLatin1Char('/'), -1);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) {
        out.problem = Words::tr("%1 could not be read.").arg(name);
        return out;
    }
    const QByteArray before = file.readAll();
    file.close();
    auto document = Sync::OptionsDocument::parse(before, syntax);
    if (document.contains(key))
        out.was = document.value(key);
    if (only && out.was != *only) {
        out.problem = Words::tr("It was changed again since then, so it can't be undone.");
        return out;
    }
    QByteArray after;
    if (document.setValue(key, to))
        after = document.toBytes();
    else
        after = key.toUtf8() + (syntax == Sync::OptionsDocument::Syntax::ColonLines ? ':' : '=') + to.toUtf8() + '\n' + before;
    if (after == before)
        return out;
    QSaveFile target(path);
    if (!target.open(QIODevice::WriteOnly) || target.write(after) != after.size() || !target.commit())
        out.problem = Words::tr("%1 could not be written.").arg(name);
    return out;
}

QList<PackChange> wayBack(const QList<PackChange>& changes)
{
    QList<PackChange> out;
    for (PackChange change : changes) {
        if (change.what == PackChange::Do::Add) {
            change.what = PackChange::Do::Remove;
        } else if (change.what == PackChange::Do::Remove) {
            change.what = PackChange::Do::Add;
        }
        std::swap(change.version, change.wasVersion);
        std::swap(change.sha1, change.wasSha1);
        out.append(change);
    }
    return out;
}

}  // namespace PortalSocial

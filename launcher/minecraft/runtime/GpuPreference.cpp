// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/GpuPreference.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "KeptFile.h"
#include "SetAside.h"

namespace Runtime {

namespace {

const QString& preferenceKey()
{
    static const QString s_key = QStringLiteral("GpuPreference");
    return s_key;
}

constexpr int StoreVersion = 1;

}  // namespace

QString GpuPreference::Pairs::value(const QString& key) const
{
    for (const auto& item : items) {
        if (item.first == key)
            return item.second;
    }
    return {};
}

void GpuPreference::Pairs::set(const QString& key, const QString& value)
{
    for (auto& item : items) {
        if (item.first == key) {
            item.second = value;
            return;
        }
    }
    items.append({ key, value });
}

void GpuPreference::Pairs::remove(const QString& key)
{
    for (qsizetype i = 0; i < items.size(); ++i) {
        if (items.at(i).first == key) {
            items.removeAt(i);
            return;
        }
    }
}

GpuPreference::Pairs GpuPreference::parsePairs(const QString& raw)
{
    Pairs pairs;
    for (const QString& part : raw.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const qsizetype equals = part.indexOf(QLatin1Char('='));
        if (equals <= 0)
            continue;  // not a setting we could carry along faithfully
        pairs.items.append({ part.left(equals).trimmed(), part.mid(equals + 1).trimmed() });
    }
    return pairs;
}

QString GpuPreference::serializePairs(const Pairs& pairs)
{
    QString out;
    for (const auto& item : pairs.items)
        out += item.first + QLatin1Char('=') + item.second + QLatin1Char(';');
    return out;
}

QString GpuPreference::registrySubKey()
{
    return QStringLiteral("Software\\Microsoft\\DirectX\\UserGpuPreferences");
}

QString GpuPreference::normalizedExePath(const QString& path)
{
    return QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
}

QString GpuPreference::storeKey(const QString& exePath)
{
    // Windows paths do not care about case, and neither does the registry value name
    return normalizedExePath(exePath).toLower();
}

GpuPrefValue GpuPreference::valueFrom(const QString& pref)
{
    if (pref.isEmpty())
        return GpuPrefValue::NotSet;
    if (pref == QLatin1String("0"))
        return GpuPrefValue::Automatic;
    if (pref == QLatin1String("1"))
        return GpuPrefValue::PowerSaving;
    if (pref == QLatin1String("2"))
        return GpuPrefValue::HighPerformance;
    return GpuPrefValue::Other;
}

auto GpuPreference::loadStore(bool* readable) const -> QMap<QString, Entry>
{
    QMap<QString, Entry> entries;
    KeptFile::State state = KeptFile::State::NotRead;
    const auto bytes = KeptFile::bytesOf(m_storePath, &state);
    if (readable)
        *readable = state != KeptFile::State::Unreadable;
    if (!bytes)
        return entries;
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(*bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject() ||
        doc.object().value(QLatin1String("formatVersion")).toInt() != StoreVersion) {
        // keep the evidence, but out of the way of the next save
        SetAside::keep(m_storePath, {});
        return entries;
    }
    for (const QJsonValue& value : doc.object().value(QLatin1String("programs")).toArray()) {
        const QJsonObject object = value.toObject();
        Entry entry;
        entry.exe = object.value(QLatin1String("exe")).toString();
        entry.hadPrevious = object.value(QLatin1String("hadPrevious")).toBool();
        entry.previousPref = object.value(QLatin1String("previousPref")).toString();
        entry.wrote = object.value(QLatin1String("wrote")).toString();
        if (!entry.exe.isEmpty())
            entries.insert(entry.exe.toLower(), entry);
    }
    return entries;
}

bool GpuPreference::saveStore(const QMap<QString, Entry>& entries, QString* error) const
{
    QJsonArray programs;
    for (const Entry& entry : entries) {
        programs.append(QJsonObject{
            { QLatin1String("exe"), entry.exe },
            { QLatin1String("hadPrevious"), entry.hadPrevious },
            { QLatin1String("previousPref"), entry.previousPref },
            { QLatin1String("wrote"), entry.wrote },
        });
    }
    const QJsonObject root{ { QLatin1String("formatVersion"), StoreVersion }, { QLatin1String("programs"), programs } };
    const QString problem = KeptFile::save(m_storePath, QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (problem.isEmpty())
        return true;
    if (error)
        *error = QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(m_storePath), problem);
    return false;
}

GpuPrefState GpuPreference::stateFor(const QString& exePath, const QMap<QString, Entry>& store) const
{
    GpuPrefState state;
    state.exe = normalizedExePath(exePath);
    state.raw = m_registry.readString(registrySubKey(), state.exe).value_or(QString());
    const QString current = parsePairs(state.raw).value(preferenceKey());
    state.value = valueFrom(current);
    const auto ours = store.constFind(storeKey(exePath));
    state.setByPortal = ours != store.constEnd() && !current.isEmpty() && parsePairs(ours->wrote).value(preferenceKey()) == current;
    return state;
}

GpuPrefState GpuPreference::read(const QString& exePath) const
{
    return stateFor(exePath, loadStore());
}

QStringList GpuPreference::programsSetByPortal() const
{
    QStringList out;
    for (const Entry& entry : loadStore())
        out.append(entry.exe);
    return out;
}

GpuPrefResult GpuPreference::setHighPerformance(const QString& exePath)
{
    GpuPrefResult result;
    bool readable = true;
    QMap<QString, Entry> store = loadStore(&readable);
    if (!readable) {
        // It holds what to put back for every other program.
        result.state = stateFor(exePath, store);
        result.message = QStringLiteral("Portal's note of the GPU preferences cannot be read right now, so nothing was changed.");
        return result;
    }
    const QString exe = normalizedExePath(exePath);
    GpuPrefState before = stateFor(exePath, store);

    if (before.value == GpuPrefValue::HighPerformance) {
        result.ok = true;
        result.state = before;
        result.message = before.setByPortal
                             ? QStringLiteral("The high performance GPU preference is already set, by Portal.")
                             : QStringLiteral("The program is already set to the high performance GPU, by you. Portal left it as it is.");
        return result;
    }

    Pairs pairs = parsePairs(before.raw);
    const QString previous = pairs.value(preferenceKey());
    pairs.set(preferenceKey(), QStringLiteral("2"));
    const QString wrote = serializePairs(pairs);

    QString error;
    if (!m_registry.writeString(registrySubKey(), exe, wrote, &error)) {
        result.state = before;
        result.message = QStringLiteral("Could not set the GPU preference: %1").arg(error);
        return result;
    }

    // an older entry here means the user changed things since, so what is current is what counts
    Entry entry;
    entry.exe = exe;
    entry.hadPrevious = !previous.isEmpty();
    entry.previousPref = previous;
    entry.wrote = wrote;
    store.insert(storeKey(exePath), entry);
    if (!saveStore(store, &error)) {
        // without the note nothing could be undone later, so do not leave the change behind
        if (before.raw.isEmpty())
            m_registry.removeValue(registrySubKey(), exe);
        else
            m_registry.writeString(registrySubKey(), exe, before.raw);
        result.state = stateFor(exePath, loadStore());
        result.message = QStringLiteral("Could not remember the GPU preference, so it was not set: %1").arg(error);
        return result;
    }

    result.ok = true;
    result.changed = true;
    result.state = stateFor(exePath, store);
    result.message = QStringLiteral("Windows is now asked to run this program on the high performance GPU.");
    return result;
}

GpuPrefResult GpuPreference::decide(AdapterEnumerator& adapters, const QString& exePath, bool wanted, bool alone)
{
    if (alone) {
        for (const QString& program : programsSetByPortal()) {
            if (storeKey(program) != storeKey(exePath))
                clear(program);
        }
    }
    return wanted ? applyIfHybrid(adapters, exePath) : clear(exePath);
}

GpuPrefResult GpuPreference::clear(const QString& exePath)
{
    GpuPrefResult result;
    bool readable = true;
    QMap<QString, Entry> store = loadStore(&readable);
    if (!readable) {
        // It holds what to put back for every other program.
        result.state = stateFor(exePath, store);
        result.message = QStringLiteral("Portal's note of the GPU preferences cannot be read right now, so nothing was changed.");
        return result;
    }
    const QString key = storeKey(exePath);
    const QString exe = normalizedExePath(exePath);
    const auto found = store.constFind(key);
    if (found == store.constEnd()) {
        result.ok = true;
        result.state = stateFor(exePath, store);
        result.message = QStringLiteral("Portal did not set a GPU preference for this program, so nothing was removed.");
        return result;
    }
    const Entry entry = *found;

    GpuPrefState now = stateFor(exePath, store);
    Pairs pairs = parsePairs(now.raw);
    const QString current = pairs.value(preferenceKey());
    const QString ours = parsePairs(entry.wrote).value(preferenceKey());

    QString error;
    if (current != ours) {
        // the user (or Windows) has changed it since, and that is theirs to keep
        store.remove(key);
        saveStore(store, nullptr);
        result.ok = true;
        result.state = stateFor(exePath, store);
        result.message = QStringLiteral("The GPU preference was changed after Portal set it, so it is left as it is now.");
        return result;
    }

    if (entry.hadPrevious)
        pairs.set(preferenceKey(), entry.previousPref);
    else
        pairs.remove(preferenceKey());

    const bool done = pairs.isEmpty() ? m_registry.removeValue(registrySubKey(), exe, &error)
                                      : m_registry.writeString(registrySubKey(), exe, serializePairs(pairs), &error);
    if (!done) {
        result.state = now;
        result.message = QStringLiteral("Could not undo the GPU preference: %1").arg(error);
        return result;
    }
    store.remove(key);
    saveStore(store, nullptr);
    result.ok = true;
    result.changed = true;
    result.state = stateFor(exePath, store);
    result.message = entry.hadPrevious ? QStringLiteral("The GPU preference is back to what it was before Portal set it.")
                                       : QStringLiteral("The GPU preference Portal set is removed.");
    return result;
}

GpuPrefResult GpuPreference::applyIfHybrid(AdapterEnumerator& adapters, const QString& exePath)
{
    const GpuTopology topology = analyzeAdapters(adapters.adapters());
    if (!topology.hybrid) {
        GpuPrefResult result;
        result.ok = true;
        result.state = read(exePath);
        result.message = topology.adapters.isEmpty()
                             ? QStringLiteral("No graphics adapters were found, so the GPU preference was not touched.")
                             : QStringLiteral("This PC has no integrated plus discrete GPU pair, so the GPU preference was not touched.");
        return result;
    }
    return setHighPerformance(exePath);
}

}  // namespace Runtime

// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsProfile.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QUrl>

#include "FriendsPlayers.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// A profile somebody has open shows what Mojang said within this long; the list only needs a day's.
constexpr qint64 OpenProfileAgeMs = 15 * 60 * 1000;

QUrl fileOf(const QString& key)
{
    return key.isEmpty() ? QUrl() : QUrl::fromLocalFile(PlayerWatch::instance()->texturePath(key));
}

}  // namespace

PlayerProfile::PlayerProfile(QObject* parent) : QObject(parent)
{
    PlayerWatch* watch = PlayerWatch::instance();
    connect(watch, &PlayerWatch::changed, this, [this](const QString& uuid) {
        if (uuid.isEmpty() || uuid == m_uuid)
            rebuild();
    });
    connect(watch, &PlayerWatch::stateChanged, this, &PlayerProfile::changed);
}

void PlayerProfile::setUuid(const QString& uuid)
{
    const QString plain = PortalSocial::plainUuid(uuid);
    if (plain == m_uuid)
        return;
    m_uuid = plain;
    emit uuidChanged();
    rebuild();
    ask();
}

void PlayerProfile::setWatching(bool watching)
{
    if (watching == m_watching)
        return;
    m_watching = watching;
    emit watchingChanged();
    ask();
}

QString PlayerProfile::dashedUuid() const
{
    return PortalSocial::dashedUuid(m_uuid);
}

void PlayerProfile::ask()
{
    if (m_watching && !m_uuid.isEmpty())
        PlayerWatch::instance()->want({ m_uuid }, OpenProfileAgeMs, true);
}

void PlayerProfile::checkNow()
{
    if (!m_uuid.isEmpty())
        PlayerWatch::instance()->retry(m_uuid);
}

QString PlayerProfile::status() const
{
    return m_uuid.isEmpty() ? QStringLiteral("idle") : PlayerWatch::instance()->status(m_uuid);
}

double PlayerProfile::retryAt() const
{
    return double(PlayerWatch::instance()->retryAt());
}

QString PlayerProfile::logState() const
{
    return PlayerWatch::instance()->logState();
}

QString PlayerProfile::setAside() const
{
    return PlayerWatch::instance()->setAsidePath();
}

void PlayerProfile::copy(const QString& text)
{
    m_lastCopied = text;
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested())
        return;
#endif
    if (QClipboard* clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}

void PlayerProfile::rebuild()
{
    const PortalSocial::PlayerRecord* r = m_uuid.isEmpty() ? nullptr : PlayerWatch::instance()->record(m_uuid);
    m_known = r != nullptr;
    m_names.clear();
    m_skins.clear();
    m_capes.clear();
    m_met.clear();
    m_wearing.clear();
    m_cape.clear();
    m_name.clear();
    m_checkedAt = 0;
    m_since = 0;
    m_capeKnown = false;
    m_missing = false;
    if (r) {
        m_missing = r->missing > 0;
        m_name = r->currentName();
        m_checkedAt = double(r->checked);
        m_since = double(r->since());
        m_capeKnown = r->capeKnown;
        // Newest first for the page; the record keeps them the other way round.
        bool marked = false;
        for (auto it = r->names.crbegin(); it != r->names.crend(); ++it) {
            const bool current = !marked && it->name == m_name;
            marked = marked || current;
            m_names.append(QVariantMap{ { "name", it->name },
                                        { "first", double(it->first) },
                                        { "last", double(it->last) },
                                        { "how", it->how },
                                        { "dated", it->dated() },
                                        { "current", current } });
        }
        for (const auto& s : r->skins) {
            const QVariantMap skin{ { "key", s.key },
                                    { "file", fileOf(s.key) },
                                    { "slim", s.slim },
                                    { "legacy", s.legacy },
                                    { "fallback", s.fallback },
                                    { "first", double(s.first) },
                                    { "last", double(s.last) },
                                    { "spells", s.spells },
                                    { "current", s.key == r->wearing },
                                    { "how", s.how },
                                    { "cape", s.cape },
                                    { "capeFile", r->capeEntry(s.cape) ? fileOf(s.cape) : QUrl() } };
            m_skins.append(skin);
            if (s.key == r->wearing)
                m_wearing = skin;
        }
        for (const auto& c : r->capes) {
            const QVariantMap cape{ { "key", c.key },
                                    { "file", fileOf(c.key) },
                                    { "scale", c.scale },
                                    { "frames", c.frames },
                                    { "first", double(c.first) },
                                    { "last", double(c.last) },
                                    { "spells", c.spells },
                                    { "current", r->capeKnown && c.key == r->cape } };
            m_capes.append(cape);
            if (r->capeKnown && c.key == r->cape)
                m_cape = cape;
        }
        for (const auto& m : r->met)
            m_met.append(QVariantMap{ { "instance", m.instance }, { "first", double(m.first) }, { "last", double(m.last) } });
    }
    emit changed();
}

}  // namespace Portal

// SPDX-License-Identifier: GPL-3.0-only
#include "WardrobeBackend.h"
#include "SystemWords.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "ShellApp.h"
#include "WardrobeHistory.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/Parsers.h"
#include "minecraft/skins/SkinList.h"
#include "minecraft/skins/SkinModel.h"
#include "settings/SettingsObject.h"
#include "skin/SkinDocument.h"
#include "skin/SkinImage.h"
#include "skin/SkinPhoto.h"

#include <QBuffer>
#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QMimeData>
#include "BaseInstance.h"
#include "InstanceList.h"
#include "wardrobe/CapeTray.h"
#include "wardrobe/LaunchOutfit.h"
#include "wardrobe/SkinFiles.h"
#include "wardrobe/WearPlan.h"
#include "portalaccount/PlayLedger.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// What the page gets where it expects "nothing".
QVariant none()
{
    // QVariant::fromValue(nullptr) says the same, but its code trips a link time warning that is an error here.
    return QVariant::fromMetaType(QMetaType::fromType<std::nullptr_t>());
}

bool isNone(const QVariant& value)
{
    return value.metaType() == QMetaType::fromType<std::nullptr_t>();
}

// The time in the address makes it a new address whenever the file is written over,
// so views that show it load it again.
QUrl fileUrl(const QString& path)
{
    QUrl url = QUrl::fromLocalFile(path);
    url.setQuery(QStringLiteral("v=%1").arg(QFileInfo(path).lastModified().toMSecsSinceEpoch()));
    return url;
}

bool isSlim(const QString& variant)
{
    return variant.compare(QLatin1String("SLIM"), Qt::CaseInsensitive) == 0;
}

QString localPathOf(const QUrl& url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

QString say(const char* text)
{
    return QCoreApplication::translate("Wardrobe", text);
}

}  // namespace

WardrobeBackend::WardrobeBackend(App* app, QObject* parent) : QObject(parent), m_app(app)
{
    m_store = new Wardrobe::OutfitStore(FS::PathCombine(APPLICATION->dataRoot(), "portal-wardrobe.json"), this);
    m_notes = new Wardrobe::SkinNotes(FS::PathCombine(APPLICATION->dataRoot(), "portal-wardrobe-notes.json"), this);
    connect(m_notes, &Wardrobe::SkinNotes::changed, this, [this] { scheduleRefresh(); });
    m_drafts = new Wardrobe::SkinDrafts(FS::PathCombine(APPLICATION->dataRoot(), "portal-wardrobe-edits.json"), this);
    m_history = new WardrobeHistory(FS::PathCombine(APPLICATION->dataRoot(), "portal-skin-history"), this);
    connect(this, &WardrobeBackend::currentChanged, this, &WardrobeBackend::wayBackChanged);
    connect(m_history, &WardrobeHistory::countChanged, this, &WardrobeBackend::wayBackChanged);
    connect(m_history, &WardrobeHistory::stateChanged, this, &WardrobeBackend::wayBackChanged);
    m_skinsDir = QDir(APPLICATION->dataRoot()).absoluteFilePath(APPLICATION->settings()->get("SkinsDir").toString());
    m_blank = MinecraftAccount::createBlankMSA();
    m_current = QVariantMap{ { "skinId", QString() }, { "file", QUrl() }, { "slim", false }, { "capeId", QString() } };
    m_lookup = QVariantMap{ { "state", "idle" }, { "name", QString() }, { "file", QUrl() }, { "slim", false }, { "message", QString() } };

    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(40);
    connect(&m_refreshTimer, &QTimer::timeout, this, [this] { refreshAll(); });
    connect(m_store, &Wardrobe::OutfitStore::changed, this, [this] {
        refreshOutfits();
        refreshCurrent();
    });

    AccountList* accounts = APPLICATION->accounts();
    connect(accounts, &AccountList::defaultAccountChanged, this, [this] { bindAccount(); });
    connect(accounts, &AccountList::listChanged, this, [this] { bindAccount(); });
    connect(accounts, &QAbstractItemModel::modelReset, this, [this] { bindAccount(); });
    bindAccount();
}

WardrobeBackend::~WardrobeBackend()
{
    if (!m_tempDir.isEmpty())
        QDir(m_tempDir).removeRecursively();
}

bool WardrobeBackend::scripted() const
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

QString WardrobeBackend::skinsDir() const
{
    return m_skinsDir;
}

QString WardrobeBackend::capesDir() const
{
    // The older skins dialog keeps cape pictures here too, so those downloads are shared.
    return FS::PathCombine(m_skinsDir, "capes");
}

bool WardrobeBackend::signedIn() const
{
#ifdef LAUNCHER_UI_DRIVER
    if (m_forceSignedIn >= 0)
        return m_forceSignedIn == 1;
#endif
    // Only a Microsoft account has a skin to change. An expired sign-in still counts:
    // the page offers the skins, and a wear request says why it did not go through.
    return m_hasAccount && m_account->accountType() == AccountType::MSA && m_account->hasProfile();
}

bool WardrobeBackend::loading() const
{
#ifdef LAUNCHER_UI_DRIVER
    if (m_forceLoading >= 0)
        return m_forceLoading == 1;
#endif
    // The skins folder is still being read.
    if (m_reading)
        return true;
    if (!m_hasAccount)
        return false;
    const bool refreshing = m_account->currentTask() != nullptr || m_account->accountState() == AccountState::Working;
    // Something is on its way only when the skin on the account is not here yet.
    return refreshing && m_current.value("file").toUrl().isEmpty();
}

void WardrobeBackend::refreshLoading()
{
    const bool now = loading();
    if (now == m_loadingNow)
        return;
    m_loadingNow = now;
    emit loadingChanged();
}

void WardrobeBackend::note(const QString& kind, const QString& title, const QString& detail)
{
    if (m_app)
        m_app->toast(kind, title, detail);
}

void WardrobeBackend::fail(const QString& what, const QString& reason)
{
    emit addFailed(what, reason);
}

// ---- the account and what follows from it

void WardrobeBackend::bindAccount()
{
    AccountList* accounts = APPLICATION->accounts();
    MinecraftAccountPtr next = accounts->defaultAccount();
    // With no default set the first account is the one a launch would use.
    if (!next && accounts->count() > 0)
        next = accounts->at(0);
    const bool real = next != nullptr;
    if (!next)
        next = m_blank;
    if (m_list && next == m_account && real == m_hasAccount)
        return;

    if (m_account)
        disconnect(m_account.get(), nullptr, this, nullptr);
    m_account = next;
    m_hasAccount = real;
    m_pretendWorn.clear();
    m_unsure = false;
    connect(m_account.get(), &MinecraftAccount::changed, this, [this] { accountTouched(); });
    connect(m_account.get(), &MinecraftAccount::activityChanged, this, [this] { accountTouched(); });

    // The list keeps the skins folder and brings in the account's own skin, so it is made for
    // this account. Reading the folder means decoding every picture in it, which is done on
    // another thread; until that comes back the list is empty and the page says it is loading.
    const QList<SkinModel> before = m_list ? m_list->skins() : QList<SkinModel>();
    delete m_list;
    m_list = new SkinList(this, m_account, SkinList::Deferred{});
    connect(m_list, &QAbstractItemModel::modelReset, this, [this] { scheduleRefresh(); });
    connect(m_list, &QAbstractItemModel::rowsInserted, this, [this] { scheduleRefresh(); });
    connect(m_list, &QAbstractItemModel::rowsRemoved, this, [this] { scheduleRefresh(); });
    connect(m_list, &QAbstractItemModel::dataChanged, this, [this] { scheduleRefresh(); });

    m_reading = true;
    const int serial = ++m_readSerial;
    const SkinList::AccountSkin skin = SkinList::accountSkinOf(m_account);
    QPointer<WardrobeBackend> self(this);
    (void)QtConcurrent::run([self, serial, dir = m_skinsDir, skin, before] {
        FS::ensureFolderPathExists(dir);
        const SkinList::Listing listing = SkinList::readFolder(dir, skin, before);
        QMetaObject::invokeMethod(
            qApp,
            [self, serial, dir, listing] {
                if (self)
                    self->skinsRead(serial, dir, listing);
            },
            Qt::QueuedConnection);
    });

    emit accountChanged();
    refreshAll();
    bindHistory();
    recordWorn(QStringLiteral("account"));
}

void WardrobeBackend::skinsRead(int serial, const QString& dir, const SkinList::Listing& listing)
{
    // The account changed while the folder was being read; the read for the new one is on its way.
    if (serial != m_readSerial)
        return;
    m_reading = false;
    m_list->adopt(dir, listing);
    refreshAll();
    // A launch that came while the folder was being read gets its outfit now.
    if (!m_waitingInstance.isEmpty()) {
        const QString instance = std::exchange(m_waitingInstance, QString());
        wearForLaunch(instance, std::exchange(m_waitingAccount, QString()), false);
    }
}

void WardrobeBackend::accountTouched()
{
    // A wear request ends by asking the account again. The skin it uploaded is tied to its address
    // when that is over, so the list must not meet the new address before then and bring it in as a stranger.
    if (m_applying) {
        m_pendingAccountUpdate = true;
        return;
    }
    importAccountSkin();
    scheduleRefresh();
    refreshLoading();
    // A sign-in or a refresh brings the account's skin with it: that is a sighting.
    bindHistory();
    recordWorn(QStringLiteral("account"));
}

// The list brings the account's skin into the folder when it is not there, but only when asked.
void WardrobeBackend::importAccountSkin()
{
    if (!m_list || !m_hasAccount || m_reading)
        return;
    const auto& skin = m_account->accountData()->minecraftProfile.skin;
    if (skin.url.isEmpty() || skin.data.isEmpty())
        return;
    if (m_list->getSelectedAccountSkin() >= 0)
        return;
    QMetaObject::invokeMethod(m_list, "update", Qt::DirectConnection);
}

void WardrobeBackend::scheduleRefresh()
{
    m_refreshTimer.start();
}

void WardrobeBackend::refreshAll()
{
    m_refreshTimer.stop();
    refreshCapes();
    refreshSkins();
    refreshOutfits();
    refreshCurrent();
    refreshLoading();
}

QString WardrobeBackend::accountSkinUrl() const
{
    return m_hasAccount ? m_account->accountData()->minecraftProfile.skin.url : QString();
}

QVariantMap WardrobeBackend::skinMap(const SkinModel& model) const
{
    const QString name = model.name();
    const QFileInfo info(model.getPath());
    QString origin = m_store->origin(name);
    const QString url = model.getURL();
    if (origin.isEmpty() && !url.isEmpty() && url == accountSkinUrl()) {
        origin = QStringLiteral("account");
        m_store->setOrigin(name, origin);
    }
    const QDateTime born = info.birthTime().isValid() ? info.birthTime() : info.lastModified();
    return QVariantMap{ { "skinId", name },
                        { "name", name },
                        { "file", fileUrl(model.getPath()) },
                        { "slim", model.getModel() == SkinModel::SLIM },
                        { "capeId", model.getCapeId() },
                        { "origin", origin },
                        { "favorite", m_notes->favourite(name) },
                        { "worn", static_cast<double>(m_notes->worn(name)) },
                        { "added", static_cast<double>(born.toMSecsSinceEpoch()) } };
}

void WardrobeBackend::refreshSkins()
{
    if (m_inOneGo)
        return;  // once, when all of it is done
    struct Row {
        qint64 added;
        QVariantMap map;
    };
    QList<Row> rows;
    QString worn;
    const QString accountUrl = accountSkinUrl();
    // An account whose skin came without an address is known by its picture alone.
    const bool byPicture = accountUrl.isEmpty() && m_hasAccount && signedIn() && Wardrobe::checkData(m_account->accountData()->minecraftProfile.skin.data).ok;
    for (int i = 0; i < m_list->rowCount(); i++) {
        const QString name = m_list->index(i).data(Qt::UserRole).toString();
        const SkinModel* model = m_list->skin(name);
        if (!model)
            continue;
        if (worn.isEmpty() && (accountUrl.isEmpty() ? byPicture : model->getURL() == accountUrl) && showsWorn(*model))
            worn = name;
        const QVariantMap map = skinMap(*model);
        rows.append({ static_cast<qint64>(map.value("added").toDouble()), map });
    }
    // Newest first, so a skin that was just added is at the top.
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.added != b.added)
            return a.added > b.added;
        return a.map.value("name").toString().localeAwareCompare(b.map.value("name").toString()) < 0;
    });

    QVariantList next;
    QHash<QString, int> at;
    for (const Row& row : std::as_const(rows)) {
        at.insert(row.map.value("skinId").toString(), static_cast<int>(next.size()));
        next.append(row.map);
    }
    m_accountSkin = worn;
    m_skinAt = at;
    if (next != m_skins) {
        m_skins = next;
        emit skinsChanged();
        if (m_historyShown)
            refreshShelfDigests();
    }
}

void WardrobeBackend::refreshCapes()
{
    QVariantList next;
    if (signedIn() && m_hasAccount) {
        const auto& capes = m_account->accountData()->minecraftProfile.capes;
        for (auto it = capes.constBegin(); it != capes.constEnd(); ++it) {
            const Cape& cape = it.value();
            const QString path = FS::PathCombine(capesDir(), cape.id + ".png");
            // The account may carry the picture already; otherwise it is fetched once and kept.
            if (!cape.data.isEmpty() && (!QFileInfo::exists(path) || QFileInfo(path).size() != cape.data.size())) {
                FS::ensureFolderPathExists(capesDir());
                QFile file(path);
                if (file.open(QIODevice::WriteOnly))
                    file.write(cape.data);
            }
            const bool have = QFileInfo::exists(path);
            if (!have && !cape.url.isEmpty())
                fetchCape(cape.id, QUrl(cape.url));
            next.append(QVariantMap{ { "capeId", cape.id },
                                     { "name", cape.alias.isEmpty() ? cape.id : cape.alias },
                                     { "file", have ? fileUrl(path) : QUrl() },
                                     { "worn", cape.id == m_account->accountData()->minecraftProfile.currentCape } });
        }
        // The one on the account leads, the rest go by name.
        QList<Wardrobe::CapeEntry> entries;
        QHash<QString, QVariant> byId;
        for (const QVariant& cape : std::as_const(next)) {
            const QVariantMap map = cape.toMap();
            entries.append({ map.value("capeId").toString(), map.value("name").toString() });
            byId.insert(map.value("capeId").toString(), cape);
        }
        next.clear();
        for (const Wardrobe::CapeEntry& entry : Wardrobe::orderCapes(entries, m_account->accountData()->minecraftProfile.currentCape))
            next.append(byId.value(entry.id));
    }
    if (next != m_capes) {
        m_capes = next;
        emit capesChanged();
    }
}

void WardrobeBackend::fetchCape(const QString& id, const QUrl& url)
{
    if (m_capeFetches.contains(id))
        return;
    m_capeFetches.insert(id);
    QNetworkReply* reply = download(url, Wardrobe::MaxSkinBytes);
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
        m_capeFetches.remove(id);
        if (reply->error() != QNetworkReply::NoError)
            return;
        const QByteArray data = reply->readAll();
        // A cape is twice as wide as it is tall.
        if (SkinKit::decodeCape(data).isNull())
            return;
        FS::ensureFolderPathExists(capesDir());
        QFile file(FS::PathCombine(capesDir(), id + ".png"));
        if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size()) {
            file.close();
            scheduleRefresh();
        }
    });
}

void WardrobeBackend::refreshCurrent()
{
    QVariantMap next{ { "skinId", QString() }, { "file", QUrl() }, { "slim", false }, { "capeId", QString() } };
    if (!m_pretendWorn.isEmpty() && signedIn()) {
        next = m_pretendWorn;
    } else if (signedIn() && m_hasAccount) {
        const auto& profile = m_account->accountData()->minecraftProfile;
        next["slim"] = isSlim(profile.skin.variant);
        next["capeId"] = profile.currentCape;
        if (!m_accountSkin.isEmpty() && m_skinAt.contains(m_accountSkin)) {
            next["skinId"] = m_accountSkin;
            next["file"] = m_skins.at(m_skinAt.value(m_accountSkin)).toMap().value("file");
        } else if (!m_reading) {
            // Worn but not kept here: the page shows it and offers to keep it.
            next["file"] = accountPicture();
        }
    }

    // The outfit is whichever one matches exactly what is worn.
    QString outfit;
    if (!next.value("skinId").toString().isEmpty()) {
        for (const Wardrobe::Outfit& candidate : m_store->outfits()) {
            if (candidate.skin == next.value("skinId").toString() && candidate.slim == next.value("slim").toBool() &&
                candidate.capeId == next.value("capeId").toString()) {
                outfit = candidate.id;
                break;
            }
        }
    }
    if (next != m_current || outfit != m_currentOutfitId) {
        m_current = next;
        m_currentOutfitId = outfit;
        emit currentChanged();
    }
}

QUrl WardrobeBackend::accountPicture()
{
    const QByteArray data = m_account->accountData()->minecraftProfile.skin.data;
    if (data.isEmpty() || !Wardrobe::checkData(data).ok)
        return {};
    const QString digest = Wardrobe::pictureDigest(data);
    const QString path = QDir(tempDir()).filePath(QStringLiteral("account-%1.png").arg(digest.left(16)));
    if (m_accountFile != path) {
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size())
            return {};
        m_accountFile = path;
    }
    return QUrl::fromLocalFile(path);
}

QString WardrobeBackend::tempDir()
{
    if (m_tempDir.isEmpty()) {
        m_tempDir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(QStringLiteral("portal-wardrobe-%1").arg(QCoreApplication::applicationPid()));
        QDir().mkpath(m_tempDir);
    }
    return m_tempDir;
}

bool WardrobeBackend::showsWorn(const SkinModel& model)
{
    const QByteArray& data = m_account->accountData()->minecraftProfile.skin.data;
    if (data != m_wornData) {
        m_wornData = data;
        m_wornPicture = SkinKit::decode(data);
        m_showsWorn.clear();
    }
    // Without a picture from the account its address has to do.
    if (m_wornPicture.isNull())
        return true;
    const QString path = model.getPath();
    const qint64 written = QFileInfo(path).lastModified().toMSecsSinceEpoch();
    const auto known = m_showsWorn.constFind(path);
    if (known != m_showsWorn.constEnd() && known->first == written)
        return known->second;
    const bool shows = model.looksLike(m_wornPicture);
    m_showsWorn.insert(path, { written, shows });
    return shows;
}

QString WardrobeBackend::digestOf(const QString& path) const
{
    const qint64 written = QFileInfo(path).lastModified().toMSecsSinceEpoch();
    const auto known = m_digests.constFind(path);
    if (known != m_digests.constEnd() && known->first == written)
        return known->second;
    QFile file(path);
    const QString digest = file.open(QIODevice::ReadOnly) ? Wardrobe::pictureDigest(file.readAll()) : QString();
    m_digests.insert(path, { written, digest });
    return digest;
}

QVariantMap WardrobeBackend::outfitMap(const Wardrobe::Outfit& outfit) const
{
    return QVariantMap{ { "outfitId", outfit.id },
                        { "name", outfit.name },
                        { "skinId", outfit.skin },
                        { "slim", outfit.slim },
                        { "capeId", outfit.capeId },
                        { "instanceIds", outfit.instances } };
}

void WardrobeBackend::refreshOutfits()
{
    QVariantList next;
    // An outfit whose skin has gone (a file removed outside the launcher) stays in the file
    // in case the skin comes back, but is not shown.
    for (const Wardrobe::Outfit& outfit : m_store->outfits()) {
        if (m_skinAt.contains(outfit.skin))
            next.append(outfitMap(outfit));
    }
    if (next != m_outfits) {
        m_outfits = next;
        emit outfitsChanged();
    }
}

bool WardrobeBackend::capeOwned(const QString& capeId) const
{
    if (capeId.isEmpty())
        return true;
    for (const QVariant& cape : m_capes) {
        if (cape.toMap().value("capeId").toString() == capeId)
            return true;
    }
    return false;
}

// ---- lookups

QVariant WardrobeBackend::skinById(const QString& id) const
{
    const auto at = m_skinAt.constFind(id);
    return at == m_skinAt.constEnd() ? none() : m_skins.at(at.value());
}

QVariant WardrobeBackend::capeById(const QString& id) const
{
    if (id.isEmpty())
        return none();
    for (const QVariant& cape : m_capes) {
        if (cape.toMap().value("capeId").toString() == id)
            return cape;
    }
    return none();
}

int WardrobeBackend::capeTilesInRow(int width, int tile, int gap, int count) const
{
    return Wardrobe::tilesInRow(width, tile, gap, count);
}

bool WardrobeBackend::capeMatches(const QString& name, const QString& words) const
{
    return Wardrobe::capeMatches(name, words);
}

QVariant WardrobeBackend::outfitById(const QString& id) const
{
    for (const QVariant& outfit : m_outfits) {
        if (outfit.toMap().value("outfitId").toString() == id)
            return outfit;
    }
    return none();
}

QVariant WardrobeBackend::outfitForInstance(const QString& instanceId) const
{
    const Wardrobe::Outfit* outfit = m_store->forInstance(instanceId);
    return outfit && m_skinAt.contains(outfit->skin) ? QVariant(outfitMap(*outfit)) : none();
}

QString WardrobeBackend::pathOf(const QString& skinId) const
{
    const SkinModel* model = m_list->skin(skinId);
    return model ? model->getPath() : QString();
}

// ---- keeping skins

QString WardrobeBackend::freeName(const QString& wanted) const
{
    return Wardrobe::uniqueName(wanted, [this](const QString& name) {
        if (m_list->getSkinIndex(name) >= 0 || QFileInfo::exists(QDir(m_skinsDir).filePath(name + ".png")))
            return true;
        // File names do not tell capital letters apart on Windows, so neither does a skin name.
        for (auto it = m_skinAt.constBegin(); it != m_skinAt.constEnd(); ++it) {
            if (it.key().compare(name, Qt::CaseInsensitive) == 0)
                return true;
        }
        return false;
    });
}

QVariant WardrobeBackend::keep(const QString& wantedName, const std::function<bool(const QString&)>& write, bool slim, const QString& capeId,
                               const QString& url, const QString& origin, QString* problem)
{
    const QString name = freeName(wantedName);
    const QString path = QDir(m_skinsDir).filePath(name + ".png");
    FS::ensureFolderPathExists(m_skinsDir);
    if (!write(path)) {
        QFile::remove(path);
        *problem = QCoreApplication::translate("Wardrobe", "The skin could not be saved in %1.").arg(QDir::toNativeSeparators(m_skinsDir));
        return none();
    }
    SkinModel model(path);
    if (!model.isValid()) {
        QFile::remove(path);
        *problem = say(QT_TRANSLATE_NOOP("Wardrobe", "That is not a skin Minecraft can use. Skins are 64 by 64 pixel PNG files."));
        return none();
    }
    model.setModel(slim ? SkinModel::SLIM : SkinModel::CLASSIC);
    model.setCapeId(capeId);
    model.setURL(url);
    m_list->updateSkin(&model);
    m_store->setOrigin(name, origin);
    if (m_inOneGo)
        return QVariantMap{ { "skinId", name } };
    refreshSkins();
    refreshOutfits();
    refreshCurrent();
    const QVariant skin = skinById(name);
    if (!m_keepQuiet)
        emit skinAdded(skin);
    return skin;
}

void WardrobeBackend::chooseFile(const QString& purpose)
{
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run has no one to pick a file; it hands over the one it was told to.
    if (UiDriver::requested()) {
        const QUrl file = m_nextFile;
        QTimer::singleShot(120, this, [this, purpose, file] { emit fileChosen(purpose, file); });
        return;
    }
#endif
    const QString start = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("Choose a skin"), start, tr("PNG images (*.png);;All files (*)"));
    if (path.isEmpty())
        return;
    emit fileChosen(purpose, QUrl::fromLocalFile(path));
}

QVariant WardrobeBackend::addFromFile(const QUrl& file, const QString& name)
{
    const QString path = localPathOf(file);
    const QString shown = QFileInfo(path).fileName().isEmpty() ? path : QFileInfo(path).fileName();
    const Wardrobe::Check check = Wardrobe::checkFile(path);
    if (!check.ok) {
        fail(shown, check.message);
        return none();
    }
    QString wanted = name.trimmed();
    if (wanted.isEmpty() || !Wardrobe::nameProblem(wanted).isEmpty())
        wanted = Wardrobe::prettyName(QFileInfo(path).completeBaseName());
    QString problem;
    const QVariant skin = keep(
        wanted, [&path](const QString& target) { return QFile::copy(path, target); }, false, QString(), QString(), QStringLiteral("file"), &problem);
    if (isNone(skin))
        fail(shown, problem);
    return skin;
}

void WardrobeBackend::addFromUrl(const QString& link)
{
    if (m_fetching)
        return;
    const QUrl url(link.trimmed(), QUrl::StrictMode);
    const bool web = url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https");
    if (!url.isValid() || !web || url.host().isEmpty()) {
        fail(link, say(QT_TRANSLATE_NOOP("Wardrobe", "That does not look like a web address. It should start with https://")));
        return;
    }
    setFetching(true);
    QNetworkReply* reply = download(url, Wardrobe::MaxSkinBytes);
    m_fetchReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, link] {
        reply->deleteLater();
        setFetching(false);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->property("tooBig").toBool()) {
            fail(link, say(QT_TRANSLATE_NOOP("Wardrobe", "That is far bigger than a skin ever is. Skins are PNG files under 1 MB.")));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            if (status == 404 || status == 410)
                fail(link, say(QT_TRANSLATE_NOOP("Wardrobe", "Nothing is at that link. The server says it is not found.")));
            else if (status > 0)
                fail(link, QCoreApplication::translate("Wardrobe", "The server answered with an error (%1).").arg(status));
            else
                fail(link, say(QT_TRANSLATE_NOOP("Wardrobe", "That link could not be reached. Check the address and your connection.")));
            return;
        }
        const QByteArray data = reply->readAll();
        const Wardrobe::Check check = Wardrobe::checkData(data, QCoreApplication::translate("Wardrobe", "link"));
        if (!check.ok) {
            fail(link, check.message);
            return;
        }
        QString problem;
        const QVariant skin = keep(
            Wardrobe::nameFromUrl(url, QCoreApplication::translate("Wardrobe", "Skin from link")),
            [&data](const QString& target) {
                QFile out(target);
                return out.open(QIODevice::WriteOnly) && out.write(data) == data.size();
            },
            false, QString(), QString(), QStringLiteral("url"), &problem);
        if (isNone(skin))
            fail(link, problem);
    });
}

QVariant WardrobeBackend::addCurrent()
{
    // The list already brings the account's skin in; this asks it to look again.
    importAccountSkin();
    refreshSkins();
    refreshCurrent();
    const QString id = m_current.value("skinId").toString();
    if (!id.isEmpty())
        return skinById(id);
    // The list only brings in a skin it has an address for. One that came without is kept from
    // the picture the account carries, and is known as the worn one by that picture.
    if (!signedIn() || !m_hasAccount)
        return none();
    const auto& profile = m_account->accountData()->minecraftProfile;
    const QByteArray data = profile.skin.data;
    const QString shown = profile.name.isEmpty() ? tr("My skin") : profile.name;
    const Wardrobe::Check check = Wardrobe::checkData(data);
    if (!check.ok) {
        fail(shown, check.message);
        return none();
    }
    QString problem;
    const QVariant kept = keep(
        Wardrobe::nameProblem(shown).isEmpty() ? shown : tr("My skin"),
        [&data](const QString& target) {
            QFile out(target);
            return out.open(QIODevice::WriteOnly) && out.write(data) == data.size();
        },
        isSlim(profile.skin.variant), profile.currentCape, profile.skin.url, QStringLiteral("account"), &problem);
    if (isNone(kept))
        fail(shown, problem);
    return kept;
}

QVariant WardrobeBackend::rename(const QString& skinId, const QString& name)
{
    if (!m_skinAt.contains(skinId))
        return none();
    const QString wanted = name.trimmed();
    if (wanted == skinId)
        return skinById(skinId);
    // The account is told which skin it gets by name when the upload ends, so that name has to stay until then.
    if (m_applying && m_applyingSkin == skinId) {
        note(QStringLiteral("warning"), tr("%1 is being put on your account").arg(skinId), tr("Wait for it to finish, then try again."));
        return none();
    }
    const auto refuse = [this, &skinId](const QString& why) {
        note(QStringLiteral("error"), tr("%1 was not renamed").arg(skinId), why);
        return none();
    };
    QString problem = Wardrobe::nameProblem(wanted);
    if (!problem.isEmpty())
        return refuse(problem);
    if (wanted.compare(skinId, Qt::CaseInsensitive) == 0)
        return refuse((OnWindows ? tr("Names that differ only in capital letters are the same name on Windows. Pick another one.") : tr("Names that differ only in capital letters are the same name to Portal. Pick another one.")));
    for (auto it = m_skinAt.constBegin(); it != m_skinAt.constEnd(); ++it) {
        if (it.key().compare(wanted, Qt::CaseInsensitive) == 0)
            return refuse(tr("You already have a skin called %1.").arg(it.key()));
    }
    if (QFileInfo::exists(QDir(m_skinsDir).filePath(wanted + ".png")))
        return refuse(tr("There is already a file called %1.png in the skins folder.").arg(wanted));

    const int row = m_list->getSkinIndex(skinId);
    if (row < 0 || !m_list->setData(m_list->index(row), wanted, Qt::EditRole))
        return refuse(tr("The file could not be renamed. Another program may have it open."));
    m_store->skinRenamed(skinId, wanted);
    m_notes->skinRenamed(skinId, wanted);
    m_drafts->skinRenamed(skinId, wanted);
    emit skinRenamed(skinId, wanted);
    if (m_editSkin == skinId) {
        m_editSkin = wanted;
        m_editName = wanted;
        emit editingChanged();
    }
    refreshAll();
    return skinById(wanted);
}

void WardrobeBackend::setArmStyle(const QString& skinId, bool slim)
{
    SkinModel* model = m_list->skin(skinId);
    if (!model || (model->getModel() == SkinModel::SLIM) == slim)
        return;
    model->setModel(slim ? SkinModel::SLIM : SkinModel::CLASSIC);
    m_list->updateSkin(model);
    refreshSkins();
}

void WardrobeBackend::setCape(const QString& skinId, const QString& capeId)
{
    SkinModel* model = m_list->skin(skinId);
    if (!model || model->getCapeId() == capeId)
        return;
    model->setCapeId(capeId);
    m_list->updateSkin(model);
    refreshSkins();
}

QVariant WardrobeBackend::duplicate(const QString& skinId)
{
    const SkinModel* model = m_list->skin(skinId);
    if (!model)
        return none();
    const QString from = model->getPath();
    const bool slim = model->getModel() == SkinModel::SLIM;
    const QString cape = model->getCapeId();
    QString problem;
    // The copy gets no address: the account's skin is found by its address, and two skins must not share it.
    const QVariant copy = keep(
        tr("%1 copy").arg(skinId), [&from](const QString& target) { return QFile::copy(from, target); }, slim, cape, QString(),
        QStringLiteral("copy"), &problem);
    if (isNone(copy))
        note(QStringLiteral("error"), tr("%1 was not copied").arg(skinId), problem);
    return copy;
}

void WardrobeBackend::remove(const QString& skinId)
{
    if (!m_skinAt.contains(skinId))
        return;
    // The list brings the account's skin back whenever it is not in the folder, so it cannot be taken out while worn.
    if (m_current.value("skinId").toString() == skinId) {
        note(QStringLiteral("warning"), tr("%1 is on your account right now").arg(skinId), tr("Wear another skin first, then delete this one."));
        return;
    }
    if (m_applying && m_applyingSkin == skinId) {
        note(QStringLiteral("warning"), tr("%1 is being put on your account").arg(skinId), tr("Wait for it to finish, then try again."));
        return;
    }
    if (!drop(skinId)) {
        note(QStringLiteral("error"), tr("%1 was not deleted").arg(skinId), tr("The file could not be removed. Another program may have it open."));
        return;
    }
    refreshAll();
    emit skinsGone({ skinId });
}

bool WardrobeBackend::drop(const QString& skinId)
{
    // The recycle bin is the first choice, like the older dialog. A scripted run only ever has throwaway files.
    const bool gone = scripted() ? m_list->deleteSkin(skinId, false) : (m_list->deleteSkin(skinId, true) || m_list->deleteSkin(skinId, false));
    if (!gone)
        return false;
    m_store->skinRemoved(skinId);
    m_notes->take(skinId);
    m_drafts->take(skinId);
    return true;
}

// ---- the wardrobe on the other PCs

bool WardrobeBackend::settled() const
{
    return !m_reading && m_list && m_list->isAdopted();
}

QList<WardrobeBackend::Saved> WardrobeBackend::saved() const
{
    QList<Saved> out;
    if (!settled())
        return out;
    for (const QVariant& value : m_skins) {
        const QVariantMap map = value.toMap();
        const QString name = map.value("skinId").toString();
        out.append({ name, pathOf(name), map.value("slim").toBool(), map.value("capeId").toString(), map.value("favorite").toBool(), static_cast<qint64>(map.value("added").toDouble()) });
    }
    return out;
}

void WardrobeBackend::inOneGo(const std::function<void()>& work)
{
    m_inOneGo = true;
    work();
    m_inOneGo = false;
    refreshAll();
}

QString WardrobeBackend::bringIn(const QString& name, const QByteArray& png, bool slim, const QString& capeId, bool favourite)
{
    if (!settled() || !Wardrobe::checkData(png).ok)
        return {};
    const QString wanted = name.trimmed();
    QString problem;
    m_keepQuiet = true;
    const QVariant skin = keep(
        Wardrobe::nameProblem(wanted).isEmpty() ? wanted : tr("Skin"),
        [&png](const QString& target) {
            QFile out(target);
            return out.open(QIODevice::WriteOnly) && out.write(png) == png.size();
        },
        slim, capeId, QString(), QString(), &problem);
    m_keepQuiet = false;
    if (isNone(skin))
        return {};
    const QString here = skin.toMap().value("skinId").toString();
    if (favourite)
        m_notes->setFavourite(here, true);
    return here;
}

bool WardrobeBackend::repaint(const QString& skinId, const QByteArray& png)
{
    SkinModel* model = m_list ? m_list->skin(skinId) : nullptr;
    if (!model || m_editSkin == skinId || m_applyingSkin == skinId || m_current.value("skinId").toString() == skinId || !Wardrobe::checkData(png).ok)
        return false;
    QSaveFile file(model->getPath());
    if (!file.open(QIODevice::WriteOnly) || file.write(png) != png.size() || !file.commit())
        return false;
    // It is not the picture any account wears under this address any more.
    model->setURL(QString());
    model->refresh();
    m_list->updateSkin(model);
    return true;
}

bool WardrobeBackend::takeOut(const QString& skinId)
{
    if (!m_list || !m_list->skin(skinId) || m_editSkin == skinId || (m_applying && m_applyingSkin == skinId) || m_current.value("skinId").toString() == skinId)
        return false;
    return drop(skinId);
}

QString WardrobeBackend::nameIt(const QString& skinId, const QString& name)
{
    const QString asked = name.trimmed();
    if (asked == skinId || (m_applying && m_applyingSkin == skinId) || !Wardrobe::nameProblem(asked).isEmpty() || asked.compare(skinId, Qt::CaseInsensitive) == 0)
        return skinId;
    const QString wanted = freeName(asked);
    const int row = m_list ? m_list->getSkinIndex(skinId) : -1;
    if (row < 0 || !m_list->setData(m_list->index(row), wanted, Qt::EditRole))
        return skinId;
    m_store->skinRenamed(skinId, wanted);
    m_notes->skinRenamed(skinId, wanted);
    m_drafts->skinRenamed(skinId, wanted);
    if (m_editSkin == skinId) {
        m_editSkin = wanted;
        m_editName = wanted;
        emit editingChanged();
    }
    return wanted;
}

void WardrobeBackend::setFavorite(const QString& skinId, bool on)
{
    if (!m_skinAt.contains(skinId))
        return;
    m_notes->setFavourite(skinId, on);
    refreshSkins();
}

int WardrobeBackend::removeMany(const QStringList& skinIds)
{
    QList<Removed> gone;
    QStringList names;
    for (const QString& skinId : skinIds) {
        const SkinModel* model = m_list->skin(skinId);
        if (!model)
            continue;
        // The one on the account stays, for the reason remove() gives.
        if (m_current.value("skinId").toString() == skinId) {
            note(QStringLiteral("warning"), tr("%1 is on your account right now").arg(skinId), tr("Wear another skin first, then delete this one."));
            continue;
        }
        // So does the one being put on it.
        if (m_applying && m_applyingSkin == skinId) {
            note(QStringLiteral("warning"), tr("%1 is being put on your account").arg(skinId), tr("Wait for it to finish, then try again."));
            continue;
        }
        Removed kept;
        kept.name = skinId;
        QFile file(model->getPath());
        if (file.open(QIODevice::ReadOnly))
            kept.png = file.readAll();
        file.close();
        kept.slim = model->getModel() == SkinModel::SLIM;
        kept.capeId = model->getCapeId();
        kept.url = model->getURL();
        kept.origin = m_store->origin(skinId);
        for (const Wardrobe::Outfit& outfit : m_store->outfits()) {
            if (outfit.skin == skinId)
                kept.outfits.append(outfit);
        }
        const bool removed = scripted() ? m_list->deleteSkin(skinId, false) : (m_list->deleteSkin(skinId, true) || m_list->deleteSkin(skinId, false));
        if (!removed)
            continue;
        kept.note = m_notes->take(skinId);
        kept.draft = m_drafts->take(skinId);
        m_store->skinRemoved(skinId);
        names.append(skinId);
        if (!kept.png.isEmpty())
            gone.append(kept);
    }
    if (names.isEmpty())
        return 0;
    const int token = ++m_removeToken;
    m_removed.insert(token, gone);
    // Only the last few can be brought back; older ones are in the recycle bin.
    m_removed.remove(token - 3);
    refreshAll();
    emit skinsGone(names);
    emit skinsRemoved(token, names);
    return int(names.size());
}

void WardrobeBackend::undoRemove(int token)
{
    const QList<Removed> back = m_removed.take(token);
    for (const Removed& kept : back) {
        QString problem;
        const QVariant skin = keep(
            kept.name,
            [&kept](const QString& target) {
                QFile out(target);
                return out.open(QIODevice::WriteOnly) && out.write(kept.png) == kept.png.size();
            },
            kept.slim, kept.capeId, kept.url, kept.origin, &problem);
        if (isNone(skin)) {
            note(QStringLiteral("error"), tr("%1 could not be restored").arg(kept.name), problem);
            continue;
        }
        const QString name = skin.toMap().value("skinId").toString();
        m_notes->restore(name, kept.note);
        m_drafts->restore(name, kept.draft);
        for (const Wardrobe::Outfit& outfit : kept.outfits) {
            const Wardrobe::Outfit again = m_store->add(outfit.name, name, outfit.slim, outfit.capeId);
            if (!outfit.instances.isEmpty())
                m_store->assign(again.id, outfit.instances);
        }
    }
    refreshAll();
}

// ---- the clipboard and dropped text

QString WardrobeBackend::takeText(const QString& text)
{
    const QString word = text.trimmed();
    if (word.isEmpty() || word.contains(QLatin1Char('\n')))
        return {};
    if (word.startsWith(QLatin1String("http://")) || word.startsWith(QLatin1String("https://"))) {
        addFromUrl(word);
        return QStringLiteral("link");
    }
    if (Wardrobe::isPlayerName(word))
        return QStringLiteral("name:") + word;
    return {};
}

QString WardrobeBackend::addFromText(const QString& text)
{
    return takeText(text);
}

QString WardrobeBackend::paste()
{
    QImage image;
    QString text;
    QList<QUrl> files;
    bool real = true;
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run never looks at the clipboard of whoever is using the PC.
    if (UiDriver::requested()) {
        real = false;
        const QString picture = m_clipboard.value("image").toString();
        if (!picture.isEmpty())
            image = QImage(picture);
        text = m_clipboard.value("text").toString();
    }
#endif
    if (real) {
        const QMimeData* data = QGuiApplication::clipboard()->mimeData();
        if (data) {
            if (data->hasUrls())
                files = data->urls();
            if (data->hasImage())
                image = qvariant_cast<QImage>(data->imageData());
            text = data->text();
        }
    }

    for (const QUrl& file : std::as_const(files)) {
        if (file.isLocalFile() && file.toLocalFile().endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) {
            addFromFile(file);
            return QStringLiteral("file");
        }
    }
    if (!image.isNull()) {
        const QString what = tr("The picture on the clipboard");
        if (image.size() != QSize(64, 64) && image.size() != QSize(64, 32)) {
            fail(what, tr("Skins are 64 by 64 pixels. This picture is %1 by %2.").arg(image.width()).arg(image.height()));
            return QStringLiteral("image");
        }
        const QString noBody = Wardrobe::bodyProblem(image);
        if (!noBody.isEmpty()) {
            fail(what, noBody);
            return QStringLiteral("image");
        }
        QString problem;
        const QVariant skin = keep(
            tr("Pasted skin"), [&image](const QString& target) { return image.save(target, "PNG"); }, false, QString(), QString(),
            QStringLiteral("file"), &problem);
        if (isNone(skin))
            fail(what, problem);
        return QStringLiteral("image");
    }
    return takeText(text);
}

// ---- skins other launchers keep

void WardrobeBackend::scanOtherLaunchers()
{
    QString roaming = Wardrobe::launcherDataFolder();
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run is pointed at a made-up folder, or looks nowhere at all.
    if (UiDriver::requested())
        roaming = m_importRoot;
#endif
    const int serial = ++m_scanSerial;
    m_scanning = true;
    emit foundChanged();
    QStringList mine;
    for (const QVariant& skin : std::as_const(m_skins))
        mine.append(pathOf(skin.toMap().value("skinId").toString()));
    QPointer<WardrobeBackend> self(this);
    (void)QtConcurrent::run([self, serial, roaming, own = m_skinsDir, mine, copies = tempDir()] {
        const QList<Wardrobe::FoundSkin> skins = Wardrobe::findLauncherSkins(roaming, own);
        for (const Wardrobe::FoundSkin& skin : skins) {
            // The page shows each one from a copy of ours, so nothing of ours holds the other launcher's file open.
            QFile out(QDir(copies).filePath(QStringLiteral("found-") + skin.digest + QStringLiteral(".png")));
            if (!out.exists() && out.open(QIODevice::WriteOnly))
                out.write(skin.png);
        }
        // Which pictures are in the wardrobe already.
        QSet<QString> have;
        for (const QString& path : mine) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly))
                have.insert(Wardrobe::pictureDigest(file.readAll()));
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, serial, skins, have] {
                if (self)
                    self->foundRead(serial, skins, have);
            },
            Qt::QueuedConnection);
    });
}

void WardrobeBackend::foundRead(int serial, const QList<Wardrobe::FoundSkin>& skins, const QSet<QString>& have)
{
    if (serial != m_scanSerial)
        return;
    m_found.clear();
    m_foundSkins.clear();
    for (const Wardrobe::FoundSkin& skin : skins) {
        const QString path = QDir(tempDir()).filePath(QStringLiteral("found-") + skin.digest + QStringLiteral(".png"));
        m_foundSkins.insert(skin.digest, skin);
        m_found.append(QVariantMap{ { "key", skin.digest },
                                    { "name", skin.name },
                                    { "launcher", skin.launcher },
                                    { "file", QUrl::fromLocalFile(path) },
                                    { "slim", skin.slim },
                                    { "have", have.contains(skin.digest) } });
    }
    m_scanning = false;
    emit foundChanged();
}

int WardrobeBackend::importFound(const QStringList& keys)
{
    int added = 0;
    for (const QString& key : keys) {
        const auto it = m_foundSkins.constFind(key);
        if (it == m_foundSkins.constEnd())
            continue;
        const Wardrobe::FoundSkin skin = it.value();
        QString problem;
        const QVariant kept = keep(
            skin.name,
            [&skin](const QString& target) {
                QFile out(target);
                return out.open(QIODevice::WriteOnly) && out.write(skin.png) == skin.png.size();
            },
            skin.slim, QString(), QString(), QStringLiteral("file"), &problem);
        if (isNone(kept))
            fail(skin.name, problem);
        else
            added++;
    }
    if (added > 0) {
        for (int i = 0; i < m_found.size(); i++) {
            QVariantMap row = m_found.at(i).toMap();
            if (keys.contains(row.value("key").toString())) {
                row["have"] = true;
                m_found[i] = row;
            }
        }
        emit foundChanged();
    }
    return added;
}

// ---- photos

QString WardrobeBackend::savePhoto(const QImage& image, const QString& skinName, const QString& pose)
{
    const QImage photo = SkinKit::finishPhoto(image);
    if (photo.isNull()) {
        note(QStringLiteral("error"), tr("The photo could not be taken"), tr("The picture came back empty. Try a smaller size."));
        return {};
    }
    QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).filePath(QStringLiteral("Portal Launcher"));
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested())
        dir = m_exportTo.isEmpty() ? FS::PathCombine(APPLICATION->dataRoot(), "exports") : m_exportTo;
#endif
    FS::ensureFolderPathExists(dir);
    QString path;
    for (int number = 0; number < 10000; number++) {
        path = QDir(dir).filePath(SkinKit::photoFileName(skinName, pose, number == 0 ? 0 : number + 1));
        if (!QFileInfo::exists(path))
            break;
    }
    if (!photo.save(path, "PNG")) {
        note(QStringLiteral("error"), tr("The photo was not saved"), tr("The file could not be written to %1.").arg(QDir::toNativeSeparators(path)));
        return {};
    }
    emit photoSaved(QDir::toNativeSeparators(path));
    return path;
}

bool WardrobeBackend::copyPhoto(const QImage& image)
{
    const QImage photo = SkinKit::finishPhoto(image);
    if (photo.isNull())
        return false;
#ifdef LAUNCHER_UI_DRIVER
    // The clipboard belongs to whoever is at the PC; a scripted run only notes what it would have put there.
    if (UiDriver::requested()) {
        m_lastCopy = QVariantMap{ { "width", photo.width() }, { "height", photo.height() } };
        return true;
    }
#endif
    QGuiApplication::clipboard()->setImage(photo);
    return true;
}

QString WardrobeBackend::keptLook(const QUrl& file) const
{
    const QString digest = digestOf(localPathOf(file));
    return digest.isEmpty() ? QString() : savedWithPicture(digest);
}

QVariant WardrobeBackend::keepLook(const QUrl& file, const QString& name, bool slim, bool wear)
{
    if (wear && m_applying)
        return none();
    const QString path = localPathOf(file);
    QVariant skin = none();
    if (const QString have = keptLook(file); !have.isEmpty()) {
        skin = skinById(have);
    } else {
        const Wardrobe::Check check = Wardrobe::checkFile(path);
        if (!check.ok) {
            fail(name, check.message);
            return none();
        }
        const QString wanted = Wardrobe::nameProblem(name).isEmpty() ? name : tr("Skin");
        QString problem;
        // Whoever asks says what happened, in its own words.
        const bool quiet = std::exchange(m_keepQuiet, true);
        skin = keep(
            wanted, [&path](const QString& target) { return QFile::copy(path, target); }, slim, QString(), QString(), QStringLiteral("player"), &problem);
        m_keepQuiet = quiet;
        if (isNone(skin)) {
            fail(name, problem);
            return none();
        }
    }
    if (wear) {
        // Trying on one after the other, the way back stays the one to their own skin.
        const QString home = wayBack();
        m_before = home.isEmpty() ? m_history->wearingKey() : home;
        startWear(skin.toMap().value("skinId").toString(), slim, m_current.value("capeId").toString(), QString());
        m_before.clear();
    }
    return skin;
}

void WardrobeBackend::saveLook(const QUrl& file, const QString& name)
{
    QFile from(localPathOf(file));
    if (!from.open(QIODevice::ReadOnly))
        return;
    const QByteArray png = from.readAll();
    QString target;
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested()) {
        const QString dir = m_exportTo.isEmpty() ? FS::PathCombine(APPLICATION->dataRoot(), "exports") : m_exportTo;
        FS::ensureFolderPathExists(dir);
        target = QDir(dir).filePath(name + ".png");
    }
#endif
    if (target.isEmpty()) {
        const QString start = QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).filePath(name + ".png");
        target = QFileDialog::getSaveFileName(nullptr, tr("Export skin"), start, tr("PNG images (*.png)"));
        if (target.isEmpty())
            return;
    }
    if (KeptFile::save(target, png).isEmpty())
        note(QStringLiteral("success"), tr("%1 is saved").arg(QFileInfo(target).fileName()), QDir::toNativeSeparators(QFileInfo(target).absolutePath()));
    else
        note(QStringLiteral("error"), tr("%1 was not exported").arg(name), tr("The file could not be written to %1.").arg(QDir::toNativeSeparators(target)));
}

void WardrobeBackend::exportSkin(const QString& skinId)
{
    const QVariant skin = skinById(skinId);
    const QString from = pathOf(skinId);
    if (isNone(skin) || from.isEmpty())
        return;
    QString target;
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested()) {
        const QString dir = m_exportTo.isEmpty() ? FS::PathCombine(APPLICATION->dataRoot(), "exports") : m_exportTo;
        FS::ensureFolderPathExists(dir);
        target = QDir(dir).filePath(skinId + ".png");
    }
#endif
    if (target.isEmpty()) {
        const QString start = QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).filePath(skinId + ".png");
        target = QFileDialog::getSaveFileName(nullptr, tr("Export skin"), start, tr("PNG images (*.png)"));
        if (target.isEmpty())
            return;
    }
    // Read before anything is written: the file to replace can be the skin itself.
    QFile file(from);
    if (!file.open(QIODevice::ReadOnly)) {
        note(QStringLiteral("error"), tr("%1 was not exported").arg(skinId), tr("That skin file could not be read."));
        return;
    }
    const QByteArray png = file.readAll();
    file.close();
    if (!KeptFile::save(target, png).isEmpty()) {
        note(QStringLiteral("error"), tr("%1 was not exported").arg(skinId), tr("The file could not be written to %1.").arg(QDir::toNativeSeparators(target)));
        return;
    }
    emit exported(skin, QDir::toNativeSeparators(target));
}

// ---- looking a player up

void WardrobeBackend::setLookup(const QString& state, const QString& name, const QUrl& file, bool slim, const QString& message)
{
    m_lookup = QVariantMap{ { "state", state }, { "name", name }, { "file", file }, { "slim", slim }, { "message", message } };
    emit lookupChanged();
}

void WardrobeBackend::clearLookup()
{
    m_lookupSerial++;
    if (m_lookupReply)
        m_lookupReply->abort();
    if (!m_lookupFile.isEmpty())
        QFile::remove(m_lookupFile);
    m_lookupFile.clear();
    m_lookupSkinUrl.clear();
    if (m_lookup.value("state").toString() != QLatin1String("idle"))
        setLookup(QStringLiteral("idle"), QString());
}

QNetworkReply* WardrobeBackend::download(const QUrl& url, qint64 limit)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, BuildConfig.USER_AGENT);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(20000);
    QNetworkReply* reply = APPLICATION->network()->get(request);
    // Nothing here is bigger than a skin, so a reply that keeps coming is not one.
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply, limit](qint64 got, qint64) {
        if (got > limit) {
            reply->setProperty("tooBig", true);
            reply->abort();
        }
    });
    return reply;
}

// A player's name leads to an id, the id to a profile that says where the skin is, and that address to the picture.
// Every step is a read; nothing about any account changes.
void WardrobeBackend::lookupPlayer(const QString& name)
{
    clearLookup();
    const QString wanted = name.trimmed();
    const int serial = m_lookupSerial;
    if (!Wardrobe::isPlayerName(wanted)) {
        setLookup(QStringLiteral("missing"), wanted);
        return;
    }
    setLookup(QStringLiteral("searching"), wanted);

    QNetworkReply* first = download(QUrl(QStringLiteral("https://api.minecraftservices.com/minecraft/profile/lookup/name/") + wanted), 64 * 1024);
    m_lookupReply = first;
    connect(first, &QNetworkReply::finished, this, [this, first, serial, wanted] {
        first->deleteLater();
        if (serial != m_lookupSerial)
            return;
        const int status = first->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (first->error() != QNetworkReply::NoError) {
            setLookup(status == 404 || status == 204 ? QStringLiteral("missing") : QStringLiteral("failed"), wanted);
            return;
        }
        const QJsonObject found = QJsonDocument::fromJson(first->readAll()).object();
        const QString id = found.value("id").toString();
        const QString proper = found.value("name").toString(wanted);
        if (id.isEmpty()) {
            setLookup(QStringLiteral("missing"), wanted);
            return;
        }

        QNetworkReply* second = download(QUrl(QStringLiteral("https://sessionserver.mojang.com/session/minecraft/profile/") + id), 256 * 1024);
        m_lookupReply = second;
        connect(second, &QNetworkReply::finished, this, [this, second, serial, proper] {
            second->deleteLater();
            if (serial != m_lookupSerial)
                return;
            QByteArray body = second->readAll();
            MinecraftProfile profile;
            if (second->error() != QNetworkReply::NoError || !Parsers::parseMinecraftProfileMojang(body, profile) || profile.skin.url.isEmpty()) {
                setLookup(QStringLiteral("failed"), proper);
                return;
            }

            QNetworkReply* third = download(QUrl(profile.skin.url), Wardrobe::MaxSkinBytes);
            m_lookupReply = third;
            const bool slim = isSlim(profile.skin.variant);
            const QString skinUrl = profile.skin.url;
            connect(third, &QNetworkReply::finished, this, [this, third, serial, proper, slim, skinUrl] {
                third->deleteLater();
                if (serial != m_lookupSerial)
                    return;
                const QByteArray data = third->readAll();
                if (third->error() != QNetworkReply::NoError) {
                    setLookup(QStringLiteral("failed"), proper);
                    return;
                }
                const Wardrobe::Check check = Wardrobe::checkData(data);
                if (!check.ok) {
                    setLookup(QStringLiteral("failed"), proper, QUrl(), false, check.message);
                    return;
                }
                // A copy to show before anything is kept.
                const QString file = QDir(tempDir()).filePath(QStringLiteral("player-%1.png").arg(serial));
                QFile out(file);
                if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size()) {
                    setLookup(QStringLiteral("failed"), proper);
                    return;
                }
                out.close();
                m_lookupFile = file;
                m_lookupSkinUrl = QUrl(skinUrl);
                setLookup(QStringLiteral("found"), proper, QUrl::fromLocalFile(file), slim);
            });
        });
    });
}

QVariant WardrobeBackend::addFromLookup()
{
    if (m_lookup.value("state").toString() != QLatin1String("found") || m_lookupFile.isEmpty())
        return none();
    const QString name = m_lookup.value("name").toString();
    const bool slim = m_lookup.value("slim").toBool();
    const QString from = m_lookupFile;
    // A player's name is what the skin is called, unless a file cannot have that name.
    const QString wanted = Wardrobe::nameProblem(name).isEmpty() ? name : name + QStringLiteral(" skin");
    QString problem;
    // The address stays with the copy, as in the older dialog, so a player's own skin is known to be the one worn.
    const QVariant skin = keep(
        wanted, [&from](const QString& target) { return QFile::copy(from, target); }, slim, QString(), m_lookupSkinUrl.toString(), QStringLiteral("player"),
        &problem);
    if (isNone(skin))
        fail(name, problem);
    return skin;
}

void WardrobeBackend::setFetching(bool on)
{
    if (m_fetching == on)
        return;
    m_fetching = on;
    emit fetchingChanged();
}

// ---- the editor

QVariant WardrobeBackend::editing() const
{
    if (!m_editDocument)
        return none();
    return QVariantMap{ { "skinId", m_editSkin }, { "name", m_editName }, { "document", QVariant::fromValue(static_cast<QObject*>(m_editDocument.data())) } };
}

bool WardrobeBackend::hasUnsavedEdits() const
{
    return m_editDocument && m_editDocument->modified();
}

bool WardrobeBackend::holdEdit(const QString& skinId, QObject* document)
{
    letGoOfEdit();
    auto* edited = qobject_cast<SkinDocument*>(document);
    if (!edited)
        return false;
    m_editDocument = edited;
    m_editSkin = skinId;
    m_editName = skinId;
    m_editConnection = connect(edited, &SkinDocument::modifiedChanged, this, [this] { emit editingChanged(); });
    m_draftConnection = connect(edited, &SkinDocument::changed, this, [this] { keepDraft(); });
    const Wardrobe::SkinDrafts::Draft draft = m_drafts->draft(skinId);
    if (!draft.isEmpty())
        edited->become(draft.picture, draft.slim);
    emit editingChanged();
    return edited->modified();
}

// Every stroke comes through here. Undone back to the saved skin, or just saved, there is nothing to keep.
void WardrobeBackend::keepDraft()
{
    if (!m_editDocument)
        return;
    if (m_editDocument->modified())
        m_drafts->keep(m_editSkin, m_editDocument->image(), m_editDocument->slim());
    else
        m_drafts->take(m_editSkin);
}

QString WardrobeBackend::keptEdit() const
{
    for (const QString& skin : m_drafts->skins()) {
        if (m_skinAt.contains(skin) && !(m_editDocument && m_editSkin == skin))
            return skin;
    }
    return {};
}

void WardrobeBackend::releaseEdit()
{
    m_drafts->take(m_editSkin);
    letGoOfEdit();
}

void WardrobeBackend::letGoOfEdit()
{
    if (!m_editDocument && m_editSkin.isEmpty())
        return;
    disconnect(m_editConnection);
    disconnect(m_draftConnection);
    m_editDocument.clear();
    m_editSkin.clear();
    m_editName.clear();
    emit editingChanged();
}

bool WardrobeBackend::saveInto(const QString& skinId, SkinDocument* document, QString* problem)
{
    SkinModel* model = m_list->skin(skinId);
    if (!model) {
        *problem = say(QT_TRANSLATE_NOOP("Wardrobe", "That skin is not in your wardrobe any more."));
        return false;
    }
    if (!document->save(QUrl::fromLocalFile(model->getPath()))) {
        *problem = document->error();
        return false;
    }
    model->setModel(document->slim() ? SkinModel::SLIM : SkinModel::CLASSIC);
    model->refresh();
    m_list->updateSkin(model);
    return true;
}

bool WardrobeBackend::saveEdited(const QString& skinId, QObject* document)
{
    auto* edited = qobject_cast<SkinDocument*>(document);
    if (!edited)
        return false;
    QString problem;
    if (!saveInto(skinId, edited, &problem)) {
        // The page shows the document's own error; anything else it could not know is said here.
        if (edited->error().isEmpty())
            note(QStringLiteral("error"), tr("%1 was not saved").arg(skinId), problem);
        return false;
    }
    refreshAll();
    return true;
}

QVariant WardrobeBackend::saveAsNew(QObject* document, const QString& name)
{
    auto* edited = qobject_cast<SkinDocument*>(document);
    if (!edited)
        return none();
    const QString wanted = name.trimmed();
    const QString problem = Wardrobe::nameProblem(wanted);
    if (!problem.isEmpty()) {
        note(QStringLiteral("error"), tr("%1 was not saved").arg(wanted), problem);
        return none();
    }
    QString failure;
    const QVariant skin = keep(
        wanted, [edited](const QString& target) { return edited->saveCopy(QUrl::fromLocalFile(target)); }, edited->slim(), QString(), QString(),
        QStringLiteral("editor"), &failure);
    // Only now: a copy that did not become a skin leaves the drawing unsaved.
    if (!isNone(skin))
        edited->markSaved();
    return skin;
}

void WardrobeBackend::exportEdited(QObject* document, const QString& name)
{
    auto* doc = qobject_cast<SkinDocument*>(document);
    if (!doc)
        return;
    QString target;
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested()) {
        const QString dir = m_exportTo.isEmpty() ? FS::PathCombine(APPLICATION->dataRoot(), "exports") : m_exportTo;
        target = QDir(dir).filePath(name + ".png");
    }
#endif
    if (target.isEmpty()) {
        const QString start = QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).filePath(name + ".png");
        target = QFileDialog::getSaveFileName(nullptr, tr("Export skin"), start, tr("PNG images (*.png)"));
        if (target.isEmpty())
            return;
    }
    if (!doc->saveCopy(QUrl::fromLocalFile(target))) {
        note(QStringLiteral("error"), tr("%1 was not exported").arg(name), doc->error());
        return;
    }
    emit exported(QVariantMap{ { "name", name } }, QDir::toNativeSeparators(target));
}

bool WardrobeBackend::saveUnsavedEdits()
{
    if (!hasUnsavedEdits())
        return true;
    QString problem;
    if (!saveInto(m_editSkin, m_editDocument, &problem)) {
        note(QStringLiteral("error"), tr("%1 was not saved").arg(m_editName), problem);
        return false;
    }
    refreshAll();
    emit editSaved(skinById(m_editSkin));
    return true;
}

void WardrobeBackend::discardUnsavedEdits()
{
    if (!m_editDocument)
        return;
    // Back to what is on disk, with the history gone.
    const QString path = pathOf(m_editSkin);
    if (!path.isEmpty())
        m_editDocument->load(QUrl::fromLocalFile(path));
    emit editsDiscarded();
}

// ---- outfits

QVariant WardrobeBackend::saveOutfit(const QString& name, const QString& skinId, bool slim, const QString& capeId)
{
    if (!m_skinAt.contains(skinId) || name.trimmed().isEmpty())
        return none();
    const Wardrobe::Outfit outfit = m_store->add(name, skinId, slim, capeId);
    return outfitById(outfit.id);
}

void WardrobeBackend::renameOutfit(const QString& outfitId, const QString& name)
{
    m_store->rename(outfitId, name);
}

void WardrobeBackend::removeOutfit(const QString& outfitId)
{
    m_store->remove(outfitId);
}

QVariant WardrobeBackend::restoreOutfit(const QVariantMap& outfit)
{
    const QString skin = outfit.value("skinId").toString();
    const QString name = outfit.value("name").toString();
    if (!m_skinAt.contains(skin) || name.trimmed().isEmpty())
        return none();
    const Wardrobe::Outfit again = m_store->add(name, skin, outfit.value("slim").toBool(), outfit.value("capeId").toString());
    const QStringList instances = outfit.value("instanceIds").toStringList();
    if (!instances.isEmpty())
        m_store->assign(again.id, instances);
    return outfitById(again.id);
}

void WardrobeBackend::assignOutfit(const QString& outfitId, const QStringList& instanceIds)
{
    m_store->assign(outfitId, instanceIds);
}

QString WardrobeBackend::launchProfileFor(const QString& instanceId, const QString& accountId) const
{
    AccountList* accounts = APPLICATION->accounts();
    QString named;
    if (!accountId.isEmpty()) {
        for (int i = 0; i < accounts->count(); i++) {
            if (accounts->at(i)->internalId() == accountId)
                named = accounts->at(i)->profileId();
        }
    }
    QString own;
    if (BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId))
        own = instance->settings()->get("InstanceAccountId").toString();
    const MinecraftAccountPtr fallback = accounts->defaultAccount();
    return Wardrobe::launchProfile(named, own, !own.isEmpty() && accounts->findAccountByProfileId(own) >= 0, fallback ? fallback->profileId() : QString());
}

QString WardrobeBackend::instanceName(const QString& instanceId) const
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    return instance ? instance->name() : instanceId;
}

bool WardrobeBackend::wearForLaunch(const QString& instanceId, const QString& accountId, bool offline)
{
    const Wardrobe::Outfit* outfit = m_store->forInstance(instanceId);
    Wardrobe::LaunchFacts facts;
    facts.hasOutfit = outfit != nullptr;
    facts.skinSaved = outfit && m_skinAt.contains(outfit->skin);
    facts.reading = m_reading;
    facts.offline = offline;
    facts.signedIn = signedIn();
    facts.busy = m_applying;
    facts.wardrobeProfile = m_hasAccount ? m_account->profileId() : QString();
    facts.launchProfile = launchProfileFor(instanceId, accountId);
#ifdef LAUNCHER_UI_DRIVER
    // A scripted account may be told it is signed in without a profile of its own.
    if (m_forceSignedIn == 1 && facts.wardrobeProfile.isEmpty())
        facts.wardrobeProfile = facts.launchProfile;
#endif

    switch (Wardrobe::decideLaunchWear(facts)) {
        case Wardrobe::LaunchWear::Wear:
            startWear(outfit->skin, outfit->slim, capeOwned(outfit->capeId) ? outfit->capeId : QString(), outfit->id, instanceId);
            return true;
        case Wardrobe::LaunchWear::Wait:
            m_waitingInstance = instanceId;
            m_waitingAccount = accountId;
            return false;
        case Wardrobe::LaunchWear::SkinGone:
            note(QStringLiteral("warning"), tr("%1 was not put on").arg(outfit->name), tr("Its skin is no longer in your wardrobe."));
            return false;
        case Wardrobe::LaunchWear::Busy:
            note(QStringLiteral("warning"), tr("%1 was not put on").arg(outfit->name), tr("Another skin was still on its way to your account."));
            return false;
        case Wardrobe::LaunchWear::OtherAccount:
            if (!facts.launchProfile.isEmpty())
                note(QStringLiteral("info"), tr("%1 was not put on").arg(outfit->name),
                     tr("%1 plays as another account. Outfits go on the account the Wardrobe dresses.").arg(instanceName(instanceId)));
            return false;
        // Nothing to say: no outfit, or a launch whose skin nobody sees.
        case Wardrobe::LaunchWear::NoOutfit:
        case Wardrobe::LaunchWear::Offline:
        case Wardrobe::LaunchWear::SignedOut:
            return false;
    }
    return false;
}

// ---- putting a skin on the account

void WardrobeBackend::signIn()
{
    // The accounts section of the settings page signs in without a dialog.
    emit m_app->navigateRequested(QStringLiteral("settings"), QVariantMap{ { QStringLiteral("section"), QStringLiteral("accounts") } });
}

void WardrobeBackend::wear(const QString& skinId, bool slim, const QString& capeId)
{
    startWear(skinId, slim, capeId, QString());
}

void WardrobeBackend::wearOutfit(const QString& outfitId)
{
    const Wardrobe::Outfit* outfit = m_store->find(outfitId);
    if (!outfit)
        return;
    const QString skin = outfit->skin;
    const bool slim = outfit->slim;
    QString cape = outfit->capeId;
    const QString name = outfit->name;
    // A cape the account does not own cannot be equipped; the skin goes on without it.
    if (signedIn() && !capeOwned(cape)) {
        note(QStringLiteral("info"), tr("That cape is not on this account"), tr("%1 goes on without it.").arg(name));
        cape.clear();
    }
    startWear(skin, slim, cape, outfitId);
}

void WardrobeBackend::setApplying(bool on)
{
    m_applying = on;
    emit applyingChanged();
}

Wardrobe::WearTransport* WardrobeBackend::makeTransport()
{
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run must never change a real account, so it gets the transport that only writes the request down.
    if (UiDriver::requested()) {
        if (!m_double) {
            m_double = new Wardrobe::RecordingWear(this);
            m_double->setStepInterval(m_stepInterval);
        }
        if (m_failNext) {
            m_failNext = false;
            m_double->failNext();
        }
        return m_double;
    }
#endif
    return new Wardrobe::LiveWear(m_account, this);
}

void WardrobeBackend::startWear(const QString& skinId, bool slim, const QString& capeId, const QString& outfitId, const QString& forInstance)
{
    if (m_applying)
        return;
    const QVariant skin = skinById(skinId);
    if (isNone(skin))
        return;
    const auto refuse = [this, &skin, &outfitId, &forInstance](const QString& reason) {
        m_applyError = reason;
        emit applyingChanged();
        emit wearFailed(skin, reason);
        // A launch asked for it, so the page may not be there to say so.
        if (!forInstance.isEmpty()) {
            const Wardrobe::Outfit* outfit = m_store->find(outfitId);
            note(QStringLiteral("error"), tr("%1 was not put on").arg(outfit ? outfit->name : skin.toMap().value("name").toString()), reason);
        }
    };
    if (!signedIn()) {
        refuse(tr("Sign in with a Microsoft account first."));
        return;
    }

    const QString path = pathOf(skinId);
    QFile file(path);
    const QByteArray png = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    file.close();
    Wardrobe::Wanted wanted;
    wanted.skin = SkinKit::decode(png);
    wanted.slim = slim;
    wanted.capeId = capeId;
    if (wanted.skin.isNull()) {
        refuse(tr("That skin file could not be read."));
        return;
    }

    // What the account has now, to send only what differs.
    Wardrobe::OnAccount now;
    if (!m_pretendWorn.isEmpty()) {
        now.skin = SkinKit::read(pathOf(m_pretendWorn.value("skinId").toString()));
        now.slim = m_pretendWorn.value("slim").toBool();
        now.capeId = m_pretendWorn.value("capeId").toString();
    } else if (m_hasAccount) {
        const auto& profile = m_account->accountData()->minecraftProfile;
        if (!profile.skin.data.isEmpty())
            now.skin = SkinKit::decode(profile.skin.data);
        now.slim = isSlim(profile.skin.variant);
        now.capeId = profile.currentCape;
    }

    WearJob job;
    job.skinId = skinId;
    job.slim = slim;
    job.capeId = capeId;
    job.outfitId = outfitId;
    job.forInstance = forInstance;
    job.before = m_before;
    job.png = png;
    job.account = m_account;
    job.plan = Wardrobe::planWear(now, wanted);
    if (m_unsure) {
        // What the account says it has may be out of date, so it does not count as a reason to leave something out.
        job.plan.uploadSkin = true;
        job.plan.changeCape = true;
    }
    if (job.plan.isEmpty()) {
        // Already how they asked for it.
        wearEnded(job, true, QString());
        return;
    }

    m_applyError.clear();
    m_applyProgress = 0;
    m_applyStage = tr("Starting");
    m_applyingSkin = skinId;
    emit applyProgressChanged();
    setApplying(true);

    Wardrobe::WearTransport* transport = makeTransport();
    connect(transport, &Wardrobe::WearTransport::stage, this, [this](const QString& text, double progress) {
        m_applyStage = text;
        m_applyProgress = qBound(0.0, progress, 1.0);
        emit applyProgressChanged();
    });
    connect(transport, &Wardrobe::WearTransport::finished, this, [this, transport, job](bool ok, const QString& reason) {
        const Wardrobe::WearOutcome outcome = transport->outcome();
        // The recording transport lives as long as the backend, so what it was handed stays to be looked at.
        disconnect(transport, nullptr, this, nullptr);
#ifdef LAUNCHER_UI_DRIVER
        if (transport != m_double)
            transport->deleteLater();
#else
        transport->deleteLater();
#endif
        wearEnded(job, ok, reason, outcome);
    });
    Wardrobe::WearRequest request;
    request.skinPath = path;
    request.plan = job.plan;
    request.picture = job.png;
#ifdef LAUNCHER_UI_DRIVER
    if (transport == m_double) {
        m_lastWear = QVariantMap{ { "skinFile", QFileInfo(path).fileName() },
                                  { "variant", job.plan.variant },
                                  { "uploadSkin", job.plan.uploadSkin },
                                  { "changeCape", job.plan.changeCape },
                                  { "capeId", job.plan.capeId },
                                  { "requests", m_double->sent().size() + 1 },
                                  { "sentForReal", false } };
    }
#endif
    transport->start(request);
}

void WardrobeBackend::wearEnded(const WearJob& job, bool ok, const QString& reason, const Wardrobe::WearOutcome& outcome)
{
    // Another account may have been picked meanwhile. What was sent is on the one it was sent for.
    const bool same = job.account == m_account;
    if (same && (outcome.unsure || outcome.confirmed))
        m_unsure = outcome.unsure;
    if (!outcome.address.isEmpty()) {
        // The account now has this picture under a new address. Keeping the address with the saved skin is what
        // makes it the one shown as worn, as in the older dialog.
        if (SkinModel* model = m_list->skin(job.skinId)) {
            model->setURL(outcome.address);
            m_list->updateSkin(model);
        }
    }
    // The page reads the skin it is told about, so one that has gone from the folder meanwhile still goes by its name.
    const auto shown = [this, &job] {
        const QVariant found = skinById(job.skinId);
        return isNone(found) ? QVariant(QVariantMap{ { "skinId", job.skinId }, { "name", job.skinId } }) : found;
    };
    const QVariant skin = shown();
    if (!ok) {
        m_applyError = reason;
        m_applyProgress = 0;
        emit applyProgressChanged();
        setApplying(false);
        // What the account said while the request ran can be taken in now, and so can the part that did go on.
        if (std::exchange(m_pendingAccountUpdate, false) || outcome.skinOn || outcome.capeOn)
            accountTouched();
        emit wearFailed(skin, reason);
        if (!job.forInstance.isEmpty()) {
            const Wardrobe::Outfit* outfit = m_store->find(job.outfitId);
            note(QStringLiteral("error"), tr("%1 was not put on for %2").arg(outfit ? outfit->name : job.skinId, instanceName(job.forInstance)), reason);
        }
        return;
    }

    m_applyError.clear();
    m_applyProgress = 1;
    if (scripted() && same) {
        // Nothing was sent, so the account is still what it was; the page is shown the outcome as if it had gone through.
        m_pretendWorn = QVariantMap{ { "skinId", job.skinId },
                                     { "file", skin.toMap().value("file") },
                                     { "slim", job.slim },
                                     { "capeId", job.capeId } };
    }
    m_notes->markWorn(job.skinId, QDateTime::currentMSecsSinceEpoch());
    setApplying(false);
    // A new skin or cape on the account counts for the play statistics; one put on for a single instance does not.
    if (job.forInstance.isEmpty() && !scripted() && same) {
        if (job.plan.uploadSkin)
            PortalAccount::PlayLedger::count(QStringLiteral("wardrobe.skin"));
        if (job.plan.changeCape)
            PortalAccount::PlayLedger::count(QStringLiteral("wardrobe.cape"));
    }
    if (same && job.forInstance.isEmpty() && !job.plan.isEmpty()) {
        m_store->wore(job.skinId, job.before);
        emit wayBackChanged();
    }
    // What was sent is what the account wears now, whether or not its profile has been asked again yet.
    if (same) {
        const SkinModel* model = m_list->skin(job.skinId);
        const QString address = job.plan.uploadSkin ? outcome.address : model ? model->getURL() : QString();
        m_history->sawWorn(job.png, address, job.slim, job.capeId, QStringLiteral("wore"));
    }
    if (std::exchange(m_pendingAccountUpdate, false)) {
        if (same)
            importAccountSkin();
        else
            accountTouched();
    }
    refreshAll();
    emit applyProgressChanged();
    emit wearSucceeded(shown());
    // Said only when something was sent; an outfit that was already on goes without a word.
    if (!job.forInstance.isEmpty() && !job.plan.isEmpty()) {
        const Wardrobe::Outfit* outfit = m_store->find(job.outfitId);
        note(QStringLiteral("success"), tr("Wearing %1").arg(outfit ? outfit->name : job.skinId), tr("Put on for %1.").arg(instanceName(job.forInstance)));
    }
}

// ---- the skins the account has worn

QObject* WardrobeBackend::history() const
{
    return m_history;
}

void WardrobeBackend::bindHistory()
{
    QString state = QStringLiteral("ready");
    if (!m_hasAccount)
        state = QStringLiteral("none");
    else if (m_account->accountType() == AccountType::Offline)
        state = QStringLiteral("offline");
    else if (!signedIn())
        state = QStringLiteral("signedOut");
    const auto& profile = m_account->accountData()->minecraftProfile;
    m_history->setAccount(state, state == QLatin1String("ready") ? profile.id : QString(), profile.name);
}

void WardrobeBackend::recordWorn(const QString& how)
{
    if (!signedIn() || !m_hasAccount)
        return;
    // A scripted run sends nothing, so what it pretends the account wears is what is seen.
    if (!m_pretendWorn.isEmpty()) {
        QFile file(pathOf(m_pretendWorn.value("skinId").toString()));
        if (file.open(QIODevice::ReadOnly))
            m_history->sawWorn(file.readAll(), QString(), m_pretendWorn.value("slim").toBool(), m_pretendWorn.value("capeId").toString(), how);
        return;
    }
    const auto& profile = m_account->accountData()->minecraftProfile;
    if (profile.skin.data.isEmpty())
        return;
    m_history->sawWorn(profile.skin.data, profile.skin.url, isSlim(profile.skin.variant), profile.currentCape, how);
}

void WardrobeBackend::historyShown(bool shown)
{
    m_historyShown = shown;
    if (!shown)
        return;
    recordWorn(QStringLiteral("wardrobe"));
    refreshShelfDigests();
}

// Which saved skin has which picture, worked out off the GUI thread: a big shelf is a lot of pictures to decode.
void WardrobeBackend::refreshShelfDigests()
{
    QList<QPair<QString, QString>> skins;
    for (const QVariant& skin : std::as_const(m_skins)) {
        const QString id = skin.toMap().value("skinId").toString();
        skins.append({ id, pathOf(id) });
    }
    const int serial = ++m_shelfSerial;
    QPointer<WardrobeBackend> self(this);
    (void)QtConcurrent::run([self, serial, skins] {
        QHash<QString, QString> byDigest;
        for (const auto& [id, path] : skins) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly) || file.size() > Wardrobe::MaxSkinBytes)
                continue;
            const QString digest = Wardrobe::pictureDigest(file.readAll());
            if (!digest.isEmpty() && !byDigest.contains(digest))
                byDigest.insert(digest, id);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, serial, byDigest] {
                if (self && serial == self->m_shelfSerial)
                    self->m_history->setShelf(byDigest);
            },
            Qt::QueuedConnection);
    });
}

QString WardrobeBackend::savedWithPicture(const QString& digest) const
{
    for (const QVariant& skin : m_skins) {
        const QString id = skin.toMap().value("skinId").toString();
        if (digestOf(pathOf(id)) == digest)
            return id;
    }
    return {};
}

QVariant WardrobeBackend::keepFromHistory(const QString& key)
{
    const QVariantMap entry = m_history->entry(key).toMap();
    if (entry.isEmpty())
        return none();
    const QString have = savedWithPicture(key);
    if (!have.isEmpty())
        return skinById(have);
    const QByteArray png = m_history->picture(key);
    if (png.isEmpty()) {
        note(QStringLiteral("error"), tr("That skin could not be kept"), tr("Its picture is missing from the history folder."));
        return none();
    }
    QString wanted = entry.value("name").toString().trimmed();
    if (wanted.isEmpty() || !Wardrobe::nameProblem(wanted).isEmpty()) {
        const qint64 seen = static_cast<qint64>(entry.value("lastSeen").toDouble());
        wanted = seen > 0 ? tr("Worn %1").arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(seen).date(), QStringLiteral("d MMM yyyy")))
                          : tr("Worn before");
    }
    const QString capeId = entry.value("capeId").toString();
    QString problem;
    // The history stays in front; the page offers the way to the shelf in its own words.
    const bool quiet = std::exchange(m_keepQuiet, true);
    const QVariant skin = keep(
        wanted,
        [&png](const QString& target) {
            QFile out(target);
            return out.open(QIODevice::WriteOnly) && out.write(png) == png.size();
        },
        entry.value("slim").toBool(), capeOwned(capeId) ? capeId : QString(), QString(), QStringLiteral("history"), &problem);
    m_keepQuiet = quiet;
    if (isNone(skin))
        note(QStringLiteral("error"), tr("That skin could not be kept"), problem);
    else if (m_historyShown)
        refreshShelfDigests();
    return skin;
}

QString WardrobeBackend::wayBack() const
{
    const Wardrobe::OutfitStore::WayBack& way = m_store->wayBack();
    if (way.before.isEmpty() || way.skin != m_current.value("skinId").toString() || way.before == m_history->wearingKey() ||
        m_history->entry(way.before).toMap().isEmpty())
        return {};
    return way.before;
}

void WardrobeBackend::wearFromHistory(const QString& key)
{
    if (m_applying)
        return;
    const QVariantMap entry = m_history->entry(key).toMap();
    if (entry.isEmpty())
        return;
    const QVariant skin = keepFromHistory(key);
    if (isNone(skin))
        return;
    // The cape it was worn with goes back on if the account still owns it; otherwise the one on now stays.
    const QString was = entry.value("capeId").toString();
    const QString cape = capeOwned(was) ? was : m_current.value("capeId").toString();
    startWear(skin.toMap().value("skinId").toString(), entry.value("slim").toBool(), cape, QString());
}

void WardrobeBackend::scanForHistory()
{
    QString roaming = Wardrobe::launcherDataFolder();
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested())
        roaming = m_importRoot;
#endif
    QList<WardrobeHistory::OwnSkin> own;
    for (const QVariant& value : std::as_const(m_skins)) {
        const QVariantMap skin = value.toMap();
        const QString id = skin.value("skinId").toString();
        // Skins that came from the history are in it already.
        if (skin.value("origin").toString() == QLatin1String("history"))
            continue;
        own.append({ pathOf(id), id, skin.value("slim").toBool(), skin.value("origin").toString() == QLatin1String("account"),
                     static_cast<qint64>(skin.value("added").toDouble()) });
    }
    int microsoft = 0;
    AccountList* accounts = APPLICATION->accounts();
    for (int i = 0; i < accounts->count(); i++)
        microsoft += accounts->at(i)->accountType() == AccountType::MSA ? 1 : 0;
    m_history->scan(roaming, m_skinsDir, own, microsoft == 1);
}

#ifdef LAUNCHER_UI_DRIVER
QVariant WardrobeBackend::lab(const QVariantMap& command)
{
    const QString op = command.value("op").toString();
    const bool on = command.value("on", true).toBool();
    const auto ensureDouble = [this] {
        if (!m_double) {
            m_double = new Wardrobe::RecordingWear(this);
            m_double->setStepInterval(m_stepInterval);
        }
        return m_double;
    };
    const auto asUrl = [](const QString& text) { return text.contains(QStringLiteral("://")) ? QUrl(text) : QUrl::fromLocalFile(text); };

    if (op == QLatin1String("signedIn")) {
        m_forceSignedIn = on ? 1 : 0;
        emit accountChanged();
        refreshAll();
        bindHistory();
        recordWorn(QStringLiteral("account"));
    } else if (op == QLatin1String("history")) {
        return m_history->labState();
    } else if (op == QLatin1String("historyScan")) {
        scanForHistory();
    } else if (op == QLatin1String("useAccount")) {
        // Another of the fixture's accounts becomes the one the Wardrobe dresses, as picking it in the account menu would.
        AccountList* accounts = APPLICATION->accounts();
        const int at = command.value("index").toInt();
        if (at >= 0 && at < accounts->count())
            accounts->setDefaultAccount(accounts->at(at));
    } else if (op == QLatin1String("loading")) {
        m_forceLoading = on ? 1 : 0;
        refreshLoading();
    } else if (op == QLatin1String("failNext")) {
        m_failNext = on;
    } else if (op == QLatin1String("slowUpload")) {
        m_stepInterval = on ? 400 : 90;
        ensureDouble()->setStepInterval(m_stepInterval);
    } else if (op == QLatin1String("nextFile")) {
        m_nextFile = asUrl(command.value("file").toString());
    } else if (op == QLatin1String("exportTo")) {
        m_exportTo = command.value("path").toString();
    } else if (op == QLatin1String("importRoot")) {
        m_importRoot = command.value("path").toString();
    } else if (op == QLatin1String("clipboard")) {
        m_clipboard = QVariantMap{ { "image", command.value("image") }, { "text", command.value("text") } };
    } else if (op == QLatin1String("lastCopy")) {
        return m_lastCopy;
    } else if (op == QLatin1String("addFile")) {
        addFromFile(asUrl(command.value("file").toString()));
    } else if (op == QLatin1String("wear")) {
        wear(command.value("skinId").toString(), command.value("slim").toBool(), command.value("capeId").toString());
    } else if (op == QLatin1String("wearOutfit")) {
        wearOutfit(command.value("outfitId").toString());
    } else if (op == QLatin1String("lastWear")) {
        return m_lastWear;
    } else if (op == QLatin1String("lookup")) {
        lookupPlayer(command.value("name").toString());
    } else if (op == QLatin1String("assignOutfit")) {
        // The same as the page's launch dialog, without the clicks.
        assignOutfit(command.value("outfitId").toString(), command.value("instanceIds").toStringList());
    } else if (op == QLatin1String("wearForLaunch")) {
        const QString instance = command.value("instanceId").toString();
        m_lastLaunch = QVariantMap{ { "instanceId", instance },
                                    { "outfit", outfitForInstance(instance).toMap().value("outfitId").toString() },
                                    { "started", wearForLaunch(instance, command.value("accountId").toString(), command.value("offline").toBool()) } };
    } else if (op == QLatin1String("state")) {
        // What the backend holds, for a script to check.
        return QVariantMap{ { "skins", m_skins.size() },
                            { "lastLaunch", m_lastLaunch },
                            { "capes", m_capes.size() },
                            { "outfits", m_outfits.size() },
                            { "signedIn", signedIn() },
                            { "loading", loading() },
                            { "current", m_current.value("skinId") },
                            { "currentOutfit", m_currentOutfitId },
                            { "skinsDir", QDir::toNativeSeparators(m_skinsDir) } };
    }
    return true;
}
#endif

}  // namespace Portal

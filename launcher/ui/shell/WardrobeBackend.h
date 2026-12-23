// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QImage>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/skins/SkinList.h"
#include "wardrobe/OutfitStore.h"
#include "wardrobe/SkinDrafts.h"
#include "wardrobe/SkinImports.h"
#include "wardrobe/SkinNotes.h"
#include "wardrobe/WearTransport.h"

class SkinDocument;
class SkinList;
class SkinModel;

namespace Portal {

class App;
class WardrobeHistory;

// The skins page: the skins saved on this PC, the capes the default account
// owns, what that account is wearing, and outfits. Wraps SkinList (the skins
// folder and its index) and the account's profile; outfits and where each skin
// came from live in a small file of their own (Wardrobe::OutfitStore).
//
// A skin's id is its name, the file name in the skins folder, so it is the same
// in every run. Putting a skin on the account goes through a WearTransport:
// scripted runs only ever get the recording one.
class WardrobeBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY accountChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QVariantList skins READ skins NOTIFY skinsChanged)
    Q_PROPERTY(QVariantList capes READ capes NOTIFY capesChanged)
    Q_PROPERTY(QVariantList outfits READ outfits NOTIFY outfitsChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY currentChanged)
    Q_PROPERTY(QVariant editing READ editing NOTIFY editingChanged)
    Q_PROPERTY(QString currentOutfitId READ currentOutfitId NOTIFY currentChanged)
    // The history's key of what was on before a skin was put on from a profile; empty when that skin is not on any more.
    Q_PROPERTY(QString wayBack READ wayBack NOTIFY wayBackChanged)
    Q_PROPERTY(bool applying READ applying NOTIFY applyingChanged)
    Q_PROPERTY(QString applyingSkinId READ applyingSkinId NOTIFY applyingChanged)
    Q_PROPERTY(double applyProgress READ applyProgress NOTIFY applyProgressChanged)
    Q_PROPERTY(QString applyStage READ applyStage NOTIFY applyProgressChanged)
    Q_PROPERTY(QString applyError READ applyError NOTIFY applyingChanged)
    Q_PROPERTY(QVariantMap lookup READ lookup NOTIFY lookupChanged)
    Q_PROPERTY(bool fetching READ fetching NOTIFY fetchingChanged)
    Q_PROPERTY(bool hasUnsavedEdits READ hasUnsavedEdits NOTIFY editingChanged)
    Q_PROPERTY(QString unsavedSkinName READ unsavedSkinName NOTIFY editingChanged)
    // An outfit tied to instances goes on when one of them launches (see wearForLaunch).
    Q_PROPERTY(bool canTieOutfits READ canTieOutfits CONSTANT)
    // The skin the account wears is always among the saved ones (the skins list brings it back
    // if it is removed), so the page does not offer to delete it.
    Q_PROPERTY(bool accountSkinStays READ accountSkinStays CONSTANT)
    // Skins found in other launchers on this PC, after scanOtherLaunchers(): { key, name, launcher, file, slim, have }.
    Q_PROPERTY(QVariantList found READ found NOTIFY foundChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY foundChanged)
    // The skins the account has worn, as far as this PC knows (WardrobeHistory). Kept here only.
    Q_PROPERTY(QObject* history READ history CONSTANT)

   public:
    explicit WardrobeBackend(App* app, QObject* parent = nullptr);
    ~WardrobeBackend() override;

    bool signedIn() const;
    bool loading() const;
    QVariantList skins() const { return m_skins; }
    QVariantList capes() const { return m_capes; }
    QVariantList outfits() const { return m_outfits; }
    QVariantMap current() const { return m_current; }
    QVariant editing() const;
    QString currentOutfitId() const { return m_currentOutfitId; }
    bool applying() const { return m_applying; }
    QString applyingSkinId() const { return m_applyingSkin; }
    double applyProgress() const { return m_applyProgress; }
    QString applyStage() const { return m_applyStage; }
    QString applyError() const { return m_applyError; }
    QVariantMap lookup() const { return m_lookup; }
    bool fetching() const { return m_fetching; }
    bool hasUnsavedEdits() const;
    QString unsavedSkinName() const { return m_editName; }
    bool canTieOutfits() const { return true; }
    bool accountSkinStays() const { return true; }
    QVariantList found() const { return m_found; }
    bool scanning() const { return m_scanning; }
    QObject* history() const;

    // The history tab came into view or left it. Seeing the page counts as seeing what the account wears.
    Q_INVOKABLE void historyShown(bool shown);
    // A history entry as a saved skin: the one already on the shelf with the same picture, or a new one.
    Q_INVOKABLE QVariant keepFromHistory(const QString& key);
    // Keeps it (as above) and puts it on the account, with the cape it had if the account still owns it.
    Q_INVOKABLE void wearFromHistory(const QString& key);
    QString wayBack() const;
    // Looks for skins this PC has that could go in the history. Reads only; the answer is history.candidates.
    Q_INVOKABLE void scanForHistory();

    // Lookups the page uses.
    Q_INVOKABLE QVariant skinById(const QString& id) const;
    Q_INVOKABLE QVariant capeById(const QString& id) const;
    // The cape picker's arithmetic and search (wardrobe/CapeTray.h).
    Q_INVOKABLE int capeTilesInRow(int width, int tile, int gap, int count) const;
    Q_INVOKABLE bool capeMatches(const QString& name, const QString& words) const;
    Q_INVOKABLE QVariant outfitById(const QString& id) const;
    Q_INVOKABLE QVariant outfitForInstance(const QString& instanceId) const;

    // Unsaved edits. While a skin is open in the editor, the editor hands its document over, and what is
    // painted is kept beside the skin until it is saved or thrown away (Wardrobe::SkinDrafts), so no way of
    // closing Portal loses it. True when changes from before went back into the document.
    Q_INVOKABLE bool holdEdit(const QString& skinId, QObject* document);
    // The edit is over: saved, or thrown away.
    Q_INVOKABLE void releaseEdit();
    // A skin with changes Portal was closed on, the last one painted on. Empty when there is none.
    Q_INVOKABLE QString keptEdit() const;
    // Writes the open edit over its skin. True when it was saved or there was nothing to save.
    Q_INVOKABLE bool saveUnsavedEdits();
    // Drops the changes (the document goes back to what is on disk) and says so.
    Q_INVOKABLE void discardUnsavedEdits();
    Q_INVOKABLE bool saveEdited(const QString& skinId, QObject* document);
    Q_INVOKABLE QVariant saveAsNew(QObject* document, const QString& name);
    // Writes what is in the editor to a file of the person's choosing, without saving the skin itself.
    Q_INVOKABLE void exportEdited(QObject* document, const QString& name);

    // Putting things on the account. Progress is in applying, applyProgress and applyStage.
    Q_INVOKABLE void wear(const QString& skinId, bool slim, const QString& capeId);
    Q_INVOKABLE void wearOutfit(const QString& outfitId);

    // Adding skins. Each ends in skinAdded, or addFailed with a reason to show.
    Q_INVOKABLE void chooseFile(const QString& purpose);
    Q_INVOKABLE QVariant addFromFile(const QUrl& file, const QString& name = QString());
    // Somebody's skin from a picture Portal has: kept in the wardrobe under `name`, once, however often this is asked. `wear`
    // puts it on as well, with the cape that is on now.
    Q_INVOKABLE QVariant keepLook(const QUrl& file, const QString& name, bool slim, bool wear = false);
    // The skin in the wardrobe with that picture, or nothing.
    Q_INVOKABLE QString keptLook(const QUrl& file) const;
    // Asks where to, and writes the picture there.
    Q_INVOKABLE void saveLook(const QUrl& file, const QString& name);
    Q_INVOKABLE void lookupPlayer(const QString& name);
    Q_INVOKABLE void clearLookup();
    Q_INVOKABLE QVariant addFromLookup();
    Q_INVOKABLE void addFromUrl(const QString& link);
    Q_INVOKABLE QVariant addCurrent();

    // Keeping them.
    Q_INVOKABLE QVariant rename(const QString& skinId, const QString& name);
    Q_INVOKABLE void setArmStyle(const QString& skinId, bool slim);
    Q_INVOKABLE void setCape(const QString& skinId, const QString& capeId);
    Q_INVOKABLE QVariant duplicate(const QString& skinId);
    Q_INVOKABLE void remove(const QString& skinId);
    Q_INVOKABLE void exportSkin(const QString& skinId);
    Q_INVOKABLE void setFavorite(const QString& skinId, bool on);
    // Deletes several at once. They can be brought back with undoRemove while the launcher runs;
    // skinsRemoved carries the token for that. Returns how many went.
    Q_INVOKABLE int removeMany(const QStringList& skinIds);
    Q_INVOKABLE void undoRemove(int token);

    // Whatever is on the clipboard, if it can be a skin: a picture, a PNG file, a link or a player name.
    // Returns "image", "file", "link", "name:<the name>" or "" when there was nothing to use.
    Q_INVOKABLE QString paste();
    // Text dropped on the page: a link is fetched, a player name is handed back as "name:<the name>".
    Q_INVOKABLE QString addFromText(const QString& text);

    // Looks for skins other launchers keep on this PC. Reads only. The answer lands in `found`.
    Q_INVOKABLE void scanOtherLaunchers();
    Q_INVOKABLE int importFound(const QStringList& keys);

    // A picture of the figure, from SkinView.takePhoto.
    Q_INVOKABLE QString savePhoto(const QImage& image, const QString& skinName, const QString& pose);
    Q_INVOKABLE bool copyPhoto(const QImage& image);

    Q_INVOKABLE QVariant saveOutfit(const QString& name, const QString& skinId, bool slim, const QString& capeId);
    Q_INVOKABLE void renameOutfit(const QString& outfitId, const QString& name);
    Q_INVOKABLE void removeOutfit(const QString& outfitId);
    Q_INVOKABLE void assignOutfit(const QString& outfitId, const QStringList& instanceIds);

    Q_INVOKABLE void signIn();

    // For the wardrobe on the player's other PCs (WardrobeFollow). None of these says anything to the player.
    struct Saved {
        QString name;
        QString path;
        bool slim = false;
        QString capeId;
        bool favourite = false;
        qint64 added = 0;
    };
    // False while the skins folder is still being read: an empty list says nothing then.
    bool settled() const;
    QList<Saved> saved() const;
    Wardrobe::OutfitStore* outfitStore() const { return m_store; }
    // Puts a skin in the folder and says under which name; empty when that did not work.
    QString bringIn(const QString& name, const QByteArray& png, bool slim, const QString& capeId, bool favourite);
    // Another picture for a skin that is here. Not while it is worn, being put on or painted on.
    bool repaint(const QString& skinId, const QByteArray& png);
    bool takeOut(const QString& skinId);
    // The name it has afterwards, which is another one when that is taken here.
    QString nameIt(const QString& skinId, const QString& name);
    // Many changes in a row show once, at the end.
    void inOneGo(const std::function<void()>& work);

    // For the launch path: puts on the outfit that `instanceId` is tied to, if there is one and
    // the game plays as the account the wardrobe dresses. True when a request was started.
    // `accountId` is the account named for this launch, if any; `offline` an offline launch.
    bool wearForLaunch(const QString& instanceId, const QString& accountId = QString(), bool offline = false);
    // Puts an outfit back after it was deleted: the fields outfits gives, instanceIds included.
    Q_INVOKABLE QVariant restoreOutfit(const QVariantMap& outfit);

#ifdef LAUNCHER_UI_DRIVER
    // Scripted runs reach the test doubles through this: signedIn, loading, failNext,
    // slowUpload, nextFile, exportTo, addFile, wear, wearOutfit, lastWear, assignOutfit, wearForLaunch, state and lookup.
    Q_INVOKABLE QVariant lab(const QVariantMap& command);
#endif

   signals:
    void accountChanged();
    void loadingChanged();
    void skinsChanged();
    void capesChanged();
    void outfitsChanged();
    void currentChanged();
    void wayBackChanged();
    void editingChanged();
    void applyingChanged();
    void applyProgressChanged();
    void lookupChanged();
    void fetchingChanged();

    void wearSucceeded(const QVariant& skin);
    void wearFailed(const QVariant& skin, const QString& reason);
    void skinAdded(const QVariant& skin);
    void addFailed(const QString& what, const QString& reason);
    void fileChosen(const QString& purpose, const QUrl& file);
    void exported(const QVariant& skin, const QString& path);
    void editSaved(const QVariant& skin);
    void editsDiscarded();
    void foundChanged();
    void skinsRemoved(int token, const QStringList& names);
    // Portal took them out of the folder because somebody asked for it.
    void skinsGone(const QStringList& names);
    void skinRenamed(const QString& from, const QString& to);
    void photoSaved(const QString& path);

   private:
    struct WearJob {
        QString skinId;
        bool slim = false;
        QString capeId;
        QString outfitId;
        QString forInstance;  // the instance whose launch asked for it, if one did
        QString before;       // put on from a profile: what was on until then, in the history
        Wardrobe::WearPlan plan;
        QByteArray png;               // the skin's file as it was sent
        MinecraftAccountPtr account;  // who gets it: another one can be picked while it is on its way
    };

    // Out of the folder into the recycle bin, with what the wardrobe knew about it.
    bool drop(const QString& skinId);
    void bindAccount();
    void skinsRead(int serial, const QString& dir, const SkinList::Listing& listing);
    void accountTouched();
    void scheduleRefresh();
    void refreshAll();
    void refreshSkins();
    void refreshCapes();
    void refreshCurrent();
    void refreshOutfits();
    void refreshLoading();
    void importAccountSkin();
    void fetchCape(const QString& id, const QUrl& url);

    QString skinsDir() const;
    QString capesDir() const;
    QVariantMap skinMap(const SkinModel& model) const;
    QVariantMap outfitMap(const Wardrobe::Outfit& outfit) const;
    QString accountSkinUrl() const;
    bool capeOwned(const QString& capeId) const;

    // Puts a new skin in the folder. `write` fills the file at the path it is given.
    QVariant keep(const QString& wantedName, const std::function<bool(const QString&)>& write, bool slim, const QString& capeId, const QString& url,
                  const QString& origin, QString* problem);
    QString freeName(const QString& wanted) const;
    void fail(const QString& what, const QString& reason);
    void note(const QString& kind, const QString& title, const QString& detail = QString());

    void startWear(const QString& skinId, bool slim, const QString& capeId, const QString& outfitId, const QString& forInstance = QString());
    // The account's own picture as a file, for showing it while it is not among the saved skins.
    QUrl accountPicture();
    QString digestOf(const QString& path) const;
    QString launchProfileFor(const QString& instanceId, const QString& accountId) const;
    QString instanceName(const QString& instanceId) const;
    void wearEnded(const WearJob& job, bool ok, const QString& reason, const Wardrobe::WearOutcome& outcome = {});
    // Whether a saved skin still has the picture that is on the account. One that was painted on since has not.
    bool showsWorn(const SkinModel& model);
    void letGoOfEdit();
    void keepDraft();
    QString tempDir();
    void setApplying(bool on);
    Wardrobe::WearTransport* makeTransport();
    void setLookup(const QString& state, const QString& name, const QUrl& file = QUrl(), bool slim = false, const QString& message = QString());
    void setFetching(bool on);
    QString pathOf(const QString& skinId) const;
    bool saveInto(const QString& skinId, SkinDocument* document, QString* problem);
    QNetworkReply* download(const QUrl& url, qint64 limit);
    bool scripted() const;

    struct Removed {
        QString name;
        QByteArray png;
        bool slim = false;
        QString capeId;
        QString url;
        QString origin;
        Wardrobe::SkinNotes::Note note;
        Wardrobe::SkinDrafts::Draft draft;
        QList<Wardrobe::Outfit> outfits;
    };
    QString takeText(const QString& text);
    void foundRead(int serial, const QList<Wardrobe::FoundSkin>& skins, const QSet<QString>& have);
    void bindHistory();
    void recordWorn(const QString& how);
    void refreshShelfDigests();
    QString savedWithPicture(const QString& digest) const;

    WardrobeHistory* m_history = nullptr;
    bool m_historyShown = false;
    int m_shelfSerial = 0;
    bool m_inOneGo = false;
    bool m_keepQuiet = false;  // a skin kept on the way to something else does not take the page to the shelf

    App* m_app;
    Wardrobe::OutfitStore* m_store;
    Wardrobe::SkinNotes* m_notes;
    Wardrobe::SkinDrafts* m_drafts;
    QHash<int, QList<Removed>> m_removed;
    int m_removeToken = 0;
    QVariantList m_found;
    QHash<QString, Wardrobe::FoundSkin> m_foundSkins;
    bool m_scanning = false;
    int m_scanSerial = 0;
    MinecraftAccountPtr m_account;
    MinecraftAccountPtr m_blank;  // stands in for an account while there is none, so the skins still show
    bool m_hasAccount = false;
    SkinList* m_list = nullptr;
    // The skins folder is read on another thread; the serial tells a late answer from the current one.
    bool m_reading = false;
    int m_readSerial = 0;
    QString m_skinsDir;

    QVariantList m_skins;
    QHash<QString, int> m_skinAt;
    QString m_accountSkin;  // the saved skin the account wears, by its address; empty when there is none
    QVariantList m_capes;
    QVariantList m_outfits;
    QVariantMap m_current;
    QString m_currentOutfitId;
    QSet<QString> m_capeFetches;
    QTimer m_refreshTimer;
    bool m_pendingAccountUpdate = false;

    QPointer<SkinDocument> m_editDocument;
    QMetaObject::Connection m_editConnection;
    QMetaObject::Connection m_draftConnection;
    QString m_editSkin;
    QString m_editName;

    bool m_applying = false;
    QString m_applyingSkin;
    QString m_before;  // for the next WearJob
    double m_applyProgress = 0;
    QString m_applyStage;
    QString m_applyError;
    // A request got no answer and the account could not be asked since: it may wear something else than it says.
    bool m_unsure = false;
    // What a recording transport pretends the account now wears. Empty when the account is real.
    QVariantMap m_pretendWorn;

    QVariantMap m_lookup;
    QUrl m_lookupSkinUrl;
    QString m_lookupFile;
    int m_lookupSerial = 0;
    QPointer<QNetworkReply> m_lookupReply;
    QString m_tempDir;
    bool m_fetching = false;
    QPointer<QNetworkReply> m_fetchReply;

    bool m_loadingNow = false;
    // Pictures of saved skins by path, with the time they were written: found again only when they change.
    mutable QHash<QString, QPair<qint64, QString>> m_digests;
    // The picture on the account, and which saved skins show it, remembered the same way.
    QByteArray m_wornData;
    QImage m_wornPicture;
    QHash<QString, QPair<qint64, bool>> m_showsWorn;
    QString m_accountFile;
    // A launch that came while the skins folder was being read: instance, account, offline.
    QString m_waitingInstance;
    QString m_waitingAccount;
#ifdef LAUNCHER_UI_DRIVER
    int m_forceSignedIn = -1;  // -1 as it is, 0 signed out, 1 signed in
    int m_forceLoading = -1;
    QUrl m_nextFile;
    QString m_exportTo;
    int m_stepInterval = 90;
    bool m_failNext = false;
    Wardrobe::RecordingWear* m_double = nullptr;
    QVariantMap m_lastWear;
    QVariantMap m_lastLaunch;
    QString m_importRoot;      // stands in for %APPDATA% when looking for other launchers
    QVariantMap m_clipboard;   // stands in for the clipboard: { image } or { text }
    QVariantMap m_lastCopy;
#endif
};

}  // namespace Portal

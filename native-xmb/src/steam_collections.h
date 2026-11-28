#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace xmb {

// One Steam library collection (the user's own groups such as "Multiplayer" or
// "Finished"). Steam stores these locally for each signed-in account, so reading
// them needs no API key, no network and no write access to Steam's files.
struct SteamCollection {
    QString id;
    QString name;
    QVector<QString> appIds;
};

using SteamCollectionList = QVector<SteamCollection>;

// Local XMB overlay stored in <data>/steam-collections-local.json so the user can
// star favorites, create custom collections, assign games (Steam or imported), and
// store per-title launch options without mutating Steam's own cloud-storage files.
struct SteamUserOverlay {
    QSet<QString> favorites;
    QHash<QString, QStringList> customCollections;
    QHash<QString, QString> launchOptions;
    // Per-title Controller Mode override (controller_mode.h): "on" or "off"; an absent id follows the global setting.
    QHash<QString, QString> controllerMode;
    bool isEmpty() const {
        return favorites.isEmpty() && customCollections.isEmpty() && launchOptions.isEmpty() && controllerMode.isEmpty();
    }
};

SteamUserOverlay loadSteamUserOverlay(const QString& dataDirectory);
bool saveSteamUserOverlay(const QString& dataDirectory, const SteamUserOverlay& overlay);
SteamCollectionList mergeSteamCollectionsWithOverlay(const SteamCollectionList& base,
                                                     const SteamUserOverlay& overlay);

// Reads the collections Steam keeps under
//   <Steam>/userdata/<accountid>/config/cloudstorage/cloud-storage-namespace-1.json
// as "user-collections.*" entries. `steamId64` defaults to the account scanSteam()
// selects. Returns an empty list (never a fabricated one) when the account has no
// collections or the file is missing; `error` explains an unreadable file only.
//
// Unassigned games are deliberately *not* returned here: Steam's implicit "All
// Games" bucket is the caller's own filter over the owned-games list.
SteamCollectionList scanSteamCollections(const QString& steamId64 = {}, QString* error = nullptr);

// The same read against one named Steam installation (no scanSteam() call, nothing else consulted). `steamId64` must
// be given. Used by the keyless library and its worker thread, which already know both.
SteamCollectionList scanSteamCollectionsIn(const QString& steamRoot, const QString& steamId64, QString* error = nullptr);

// Steam's own Hidden collection is the cloud-storage entry "user-collections.hidden" (id "hidden", name "Hidden"; read
// against a real account's file on 2026-11-28, audit/STEAM-WORKFLOW-SPEC-2026-11-27.md R-L4). A game in it is a
// hidden game: the Game column and the library folders leave it out, and only the Hidden folder lists it (R-L5). A
// collection the user named "Hidden" has an id of its own ("uc-..."), so only the id counts.
bool steamIsHiddenCollection(const SteamCollection& collection);
// The app ids of Steam's own Hidden collection in `collections` (Steam's raw list, not the XMB overlay merge); empty when
// the account has hidden nothing.
QSet<QString> steamHiddenAppIds(const SteamCollectionList& collections);

// SteamID64 -> the 32-bit account id used in userdata/ directory names.
bool steamAccountId(const QString& steamId64, QString* accountId);

} // namespace xmb

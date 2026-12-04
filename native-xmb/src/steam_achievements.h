#pragma once

// Steam achievements as PS3 trophies, read from the signed-in account's own files in the local Steam installation.
// No Web API key and no account data leave the PC: the only network use (steam_achievement_fetch.h) asks Valve's
// public, keyless endpoints for an app's global unlock percentages and its achievement icons, by app id alone.
//
// Sources, all under <steam>/appcache/stats/ and read-only (Valve's binary KeyValues, see parseBinaryKeyValues):
//   UserGameStatsSchema_<appid>.bin
//       "<appid>" { gamename, stats { <statid> { type "ACHIEVEMENTS" (or 4), bits { <bit> { name, display {
//       name { english, german, ..., token }, desc { ... }, hidden, icon, icon_gray } } } } } }
//   UserGameStats_<accountid>_<appid>.bin        (accountid = SteamID64 - 76561197960265728)
//       "cache" { crc, PendingChanges, <statid> { data <int32 bit field>, AchievementTimes { <bit> <unix secs> } } }
//
// Steam has no grades. The owner's rule (2026-11-30): an achievement earned by fewer than 5% of players is Gold, fewer
// than 20% Silver, everything else (and anything whose percentage is unknown) Bronze. A Platinum is added only when
// every achievement in the game is earned; it carries the latest unlock time. Global percentages come from the
// cached keyless endpoint, falling back to the percentages Steam's own library cache holds for some achievements
// (userdata/<accountid>/config/librarycache/<appid>.json, "flAchieved").

#include <QByteArray>
#include <QChar>
#include <QHash>
#include <QString>
#include <QStringView>
#include <QVector>

namespace xmb {

struct KvNode {
    enum class Type { Block, String, Int32, Float32, UInt64, Int64 };
    QString key;
    Type type = Type::Block;
    QString text;          // String
    qint64 number = 0;     // Int32, UInt64 (as signed), Int64
    double real = 0;       // Float32
    QVector<KvNode> children;

    const KvNode* child(QStringView name) const;   // case-insensitive, first match
    QString str() const;                           // String text, or the number as text
    qint64 integer() const;                        // number, or a String parsed as an integer (0 when not one)
};

// Valve binary KeyValues: <type byte> <key cstring> <value>, type 0 = block (ends at 0x08), 1 = cstring,
// 2 = int32, 3 = float32, 7 = uint64, 10 = int64; everything little-endian. Fills root's children with the
// top-level entries. Bounded (depth 32, 200000 nodes); any unknown type or overrun fails the whole document.
// Delegates to Rust (`steam-vdf/src/bkv.rs`) when XMB_USE_RUST_EDGE is defined, else the C++ reference.
bool parseBinaryKeyValues(const QByteArray& bytes, KvNode& root, QString* error = nullptr);
bool parseBinaryKeyValuesCpp(const QByteArray& bytes, KvNode& root, QString* error = nullptr);
#if defined(XMB_USE_RUST_EDGE) || defined(XMB_HAVE_RUST_STEAM_VDF)
bool parseBinaryKeyValuesRust(const QByteArray& bytes, KvNode& root, QString* error = nullptr);
#endif

struct SteamAchievement {
    QString apiName;
    int statId = 0, bit = 0;
    QString name, description;
    bool hidden = false;
    QString icon, iconGray;            // file names on Valve's community CDN (steamAchievementIconUrl)
    bool unlocked = false;
    qint64 unlockedUnixSecs = 0;
    double globalPercent = -1;         // -1 = unknown
    QChar grade = QLatin1Char('B');
};

struct SteamAchievementSet {
    QString appId, gameName;
    QVector<SteamAchievement> achievements;   // schema order (stat id, then bit)
    int unlockedCount = 0;
    qint64 latestUnlockUnixSecs = 0;
    int gold = 0, silver = 0, bronze = 0;     // earned, by grade
    bool platinum = false;                    // every achievement earned
    bool complete() const { return !achievements.isEmpty() && unlockedCount == achievements.size(); }
};

// The owner's grade rule (see above). Unknown (< 0) is Bronze.
QChar steamAchievementGrade(double globalPercent);

// Steam's language key for the system locale ("english", "german", "schinese", ...); "english" when unmapped.
QString steamLanguageForSystem();

// "76561197960265729" -> "1". Empty for anything that is not a SteamID64 of an individual account.
QString steamAccountIdFromSteamId64(const QString& steamId64);

// https://shared.steamstatic.com/community_assets/images/apps/<appid>/<file>; empty for an unsafe file name.
QString steamAchievementIconUrl(const QString& appId, const QString& file);

// Pure parsers. The schema fills gameName and the achievement list (localized to `language`, English fallback);
// the user stats set unlocked/unlockedUnixSecs. Neither touches counts or grades: finishSteamAchievementSet does.
bool parseSteamAchievementSchema(const QByteArray& bytes, const QString& language, SteamAchievementSet& out);
bool applySteamUserStats(const QByteArray& bytes, SteamAchievementSet& set);
// {"achievementpercentages":{"achievements":[{"name":"X","percent":"12.3"}]}} (percent may be a number or string).
QHash<QString, double> parseGlobalAchievementPercentages(const QByteArray& json);
// librarycache/<appid>.json: every strID/flAchieved pair in its "achievements" and "achievementmap" sections.
QHash<QString, double> parseLibraryCacheAchievementPercentages(const QByteArray& json);
// Applies percentages (by API name), grades every achievement and fills the counts.
void finishSteamAchievementSet(SteamAchievementSet& set, const QHash<QString, double>& percentages);

// Where the keyless percentages for an app are cached: <cacheDir>/<appid>.json (the raw endpoint response).
QString steamAchievementRarityPath(const QString& cacheDir, const QString& appId);
// Where one icon is cached: <cacheDir>/<appid>/<file>.
QString steamAchievementIconPath(const QString& cacheDir, const QString& appId, const QString& file);

// One game's set for the account, or an empty set (no schema, no achievements, no stats file for the account).
// `cacheDir` holds the rarity files and icons (may be empty). Safe off the GUI thread.
SteamAchievementSet readSteamAchievementSet(const QString& steamRoot, const QString& steamId64, const QString& appId,
                                            const QString& cacheDir, const QString& language);

// Every game with an achievement schema and a stats file for this account, latest unlock first, then by name.
// Bounded to `limit`. XMB_STEAM_ACTIVITY=0 or XMB_STEAM_ACHIEVEMENTS=0 returns nothing. Safe off the GUI thread.
QVector<SteamAchievementSet> scanSteamAchievementSets(const QString& steamRoot, const QString& steamId64,
                                                      const QString& cacheDir, const QString& language, int limit = 256);
// Cheap existence test for the same set (file names only, plus one schema parse at most).
bool hasSteamAchievementSets(const QString& steamRoot, const QString& steamId64);

// App ids whose user stats file for this account exists, with its modification time (ms since epoch).
QHash<QString, qint64> steamUserStatsFiles(const QString& steamRoot, const QString& steamId64);

} // namespace xmb

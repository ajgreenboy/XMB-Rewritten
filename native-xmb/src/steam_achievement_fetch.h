#pragma once

// The only network use of Steam trophies (steam_achievements.h): Valve's public, keyless endpoints, asked by app id
// alone, never with an account id, key or cookie.
//   rarity  https://api.steampowered.com/ISteamUserStats/GetGlobalAchievementPercentagesForApp/v2/?gameid=<appid>
//           cached raw as <cacheDir>/<appid>.json and refreshed after 7 days
//   icons   https://shared.steamstatic.com/community_assets/images/apps/<appid>/<file>, cached as
//           <cacheDir>/<appid>/<file>, kept once fetched (the file name is the image's hash)
// Requests run four at a time; a response is written only when it is a 200 that parses (JSON or a decodable image).

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

class QNetworkAccessManager;

namespace xmb {

class SteamAchievementFetch : public QObject {
    Q_OBJECT
public:
    explicit SteamAchievementFetch(QString cacheDir, QObject* parent = nullptr);
    QString cacheDir() const { return cacheDir_; }
    // XMB_STEAM_ACTIVITY=0, XMB_STEAM_ACHIEVEMENTS=0 or XMB_STEAM_ACHIEVEMENT_FETCH=0 turn every request off.
    static bool enabled();
    void fetchRarity(const QStringList& appIds);
    void fetchIcons(const QString& appId, const QStringList& files);

signals:
    // New data for an app reached the cache (emitted once per app per burst, after its queued requests finish).
    void appUpdated(const QString& appId);

private:
    struct Job { QString appId, url, path; bool image = false; };
    void pump();
    void finished(const Job& job, bool wrote);

    QString cacheDir_;
    QNetworkAccessManager* network_ = nullptr;
    QVector<Job> queue_;
    QSet<QString> queued_;              // paths queued or in flight
    QHash<QString, int> pendingPerApp_;
    QSet<QString> changedApps_;
    int running_ = 0;
};

} // namespace xmb

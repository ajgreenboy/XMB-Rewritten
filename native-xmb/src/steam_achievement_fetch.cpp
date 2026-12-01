#include "steam_achievement_fetch.h"

#include "steam_achievements.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>

namespace xmb {
namespace {
constexpr int kParallel = 4;
constexpr qint64 kRarityMaxAgeSecs = 7 * 24 * 3600;
constexpr qint64 kMaxResponseBytes = 4 * 1024 * 1024;
constexpr int kMaxQueue = 4096;
}

SteamAchievementFetch::SteamAchievementFetch(QString cacheDir, QObject* parent)
    : QObject(parent), cacheDir_(QDir::cleanPath(cacheDir)), network_(new QNetworkAccessManager(this)) {}

bool SteamAchievementFetch::enabled() {
    return qEnvironmentVariable("XMB_STEAM_ACTIVITY") != QLatin1String("0") &&
           qEnvironmentVariable("XMB_STEAM_ACHIEVEMENTS") != QLatin1String("0") &&
           qEnvironmentVariable("XMB_STEAM_ACHIEVEMENT_FETCH") != QLatin1String("0");
}

void SteamAchievementFetch::fetchRarity(const QStringList& appIds) {
    if (!enabled() || cacheDir_.isEmpty()) return;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    for (const QString& appId : appIds) {
        const QString path = steamAchievementRarityPath(cacheDir_, appId);
        if (path.isEmpty() || queued_.contains(path) || queue_.size() >= kMaxQueue) continue;
        const QFileInfo info(path);
        if (info.isFile() && now - info.lastModified().toSecsSinceEpoch() < kRarityMaxAgeSecs) continue;
        queue_.push_back({appId, QStringLiteral("https://api.steampowered.com/ISteamUserStats/"
                                                "GetGlobalAchievementPercentagesForApp/v2/?gameid=%1").arg(appId), path, false});
        queued_.insert(path);
        ++pendingPerApp_[appId];
    }
    pump();
}

void SteamAchievementFetch::fetchIcons(const QString& appId, const QStringList& files) {
    if (!enabled() || cacheDir_.isEmpty()) return;
    for (const QString& file : files) {
        const QString url = steamAchievementIconUrl(appId, file);
        const QString path = steamAchievementIconPath(cacheDir_, appId, file);
        if (url.isEmpty() || path.isEmpty() || queued_.contains(path) || queue_.size() >= kMaxQueue) continue;
        if (QFileInfo(path).isFile()) continue;
        queue_.push_back({appId, url, path, true});
        queued_.insert(path);
        ++pendingPerApp_[appId];
    }
    pump();
}

void SteamAchievementFetch::pump() {
    while (running_ < kParallel && !queue_.isEmpty()) {
        const Job job = queue_.takeFirst();
        ++running_;
        QNetworkRequest request{QUrl(job.url)};
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(20000);
        QNetworkReply* reply = network_->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, job] {
            reply->deleteLater();
            --running_;
            bool wrote = false;
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            // A game whose stats are not public answers 403 (or 404): remember that as an empty answer for the
            // usual 7 days instead of asking again on every visit. Grades then fall back to the library cache.
            if (!job.image && (status == 403 || status == 404) && QDir().mkpath(QFileInfo(job.path).absolutePath())) {
                QSaveFile out(job.path);
                if (out.open(QIODevice::WriteOnly) && out.write("{}") == 2 && out.commit())
                    qInfo().noquote() << "steam trophies: no public percentages for app" << job.appId << "(status" << status << ")";
            } else if (reply->error() == QNetworkReply::NoError && status == 200) {
                const QByteArray body = reply->read(kMaxResponseBytes + 1);
                const bool sane = !body.isEmpty() && body.size() <= kMaxResponseBytes &&
                    (job.image ? !QImage::fromData(body).isNull() : QJsonDocument::fromJson(body).isObject());
                if (sane && QDir().mkpath(QFileInfo(job.path).absolutePath())) {
                    QSaveFile out(job.path);
                    wrote = out.open(QIODevice::WriteOnly) && out.write(body) == body.size() && out.commit();
                }
            }
            if (!wrote && status != 403 && status != 404) qInfo().noquote() << "steam trophies: fetch failed" << job.url << "status" << status << reply->errorString();
            finished(job, wrote);
            pump();
        });
    }
}

void SteamAchievementFetch::finished(const Job& job, bool wrote) {
    queued_.remove(job.path);
    if (wrote) changedApps_.insert(job.appId);
    if (--pendingPerApp_[job.appId] > 0) return;
    pendingPerApp_.remove(job.appId);
    if (changedApps_.remove(job.appId)) emit appUpdated(job.appId);
}

} // namespace xmb

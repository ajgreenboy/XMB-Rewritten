#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QUrl>
#include <QSet>
#include <atomic>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

namespace xmb {

class SteamArtwork final : public QObject {
    Q_OBJECT
public:
    explicit SteamArtwork(QString cacheDirectory, QObject* parent = nullptr);
    ~SteamArtwork() override;

    // Cache path ends in <appId>.image; readers should detect the image format from content.
    static QString cachePath(QString cacheDirectory, QString appId);
    static QString heroCachePath(QString cacheDirectory, QString appId);
    void requestHero(const QString& appId);
    // PS3-style tile art (logo_tiles.h): the transparent logo from Steam's CDN, one title at a time, at most 64 per call.
    // A cached file, a recent 404 memo or an earlier attempt this session skips the title: no retry loops.
    void requestLogos(QStringList appIds);

    // Supersedes previous work. At most 32 unique numeric app IDs are fetched.
    void refresh(QStringList appIds);

signals:
    void loaded(QString appId, QImage image);
    void heroReady(QString appId, QString path);
    void logoReady(QString appId, QString path);

private:
    using ResponseHandler = std::function<void(const QByteArray&, int, int)>;

    // The hero is fetched at 3840 wide (library_hero_2x.jpg) when Steam has one, else at 1920 (library_hero.jpg).
    // `upgrade` = a cached 1920 file exists: a missing 2x leaves it alone instead of fetching the 1x again.
    void fetchHero(const QString& appId, const QString& path, bool wide, bool upgrade);
    void pumpLogos();
    void fetchLogo(const QString& appId, const QUrl& url, int redirects);
    void finishLogo();
    bool isCurrent(quint64 generation) const;
    void cancelRequests();
    void pump(quint64 generation);
    void requestMetadata(const QString& appId, quint64 generation);
    void requestImage(const QString& appId, quint64 generation, const QUrl& url);
    void get(const QString& appId, quint64 generation, const QUrl& url, bool imageRequest,
             int redirectCount, ResponseHandler handler);
    void decodeAndCache(const QString& appId, quint64 generation, QByteArray bytes);
    void finishJob(const QString& appId, quint64 generation, QImage image = {});

    QString cacheDirectory_;
    QNetworkAccessManager* network_ = nullptr;
    QNetworkAccessManager* heroNetwork_ = nullptr;
    QVector<QNetworkReply*> replies_;
    QStringList pendingAppIds_;
    std::shared_ptr<std::atomic<quint64>> workerGeneration_;
    quint64 generation_ = 0;
    int activeJobs_ = 0;
    QSet<QString> heroRequests_;
    QSet<QString> heroChecked_;   // titles whose hero resolution was looked at this session: one check each
    QStringList logoQueue_;
    QSet<QString> logoTried_;
    bool logoActive_ = false;
};

} // namespace xmb

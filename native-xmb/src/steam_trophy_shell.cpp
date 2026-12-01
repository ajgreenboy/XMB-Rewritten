// Steam achievements as PS3 trophies, the Shell side (steam_achievements.h has the data rules, trophy_data.h the rows).
//  - The Trophy Collection and per-game pages are built on a worker from a SteamTrophySource snapshot.
//  - Opening them asks SteamAchievementFetch for the keyless rarity data and icons; when those land the open page is
//    rebuilt in place (selection kept), so grades and icons appear without leaving the page.
//  - A 20 s poll lists the account's UserGameStats files (names and times only); a changed file is re-read on a worker
//    and every newly earned achievement raises the firmware's trophy notification (grade texture, snd_trophy), plus
//    the Platinum when that unlock completes the game. The first poll for an account only records the baseline.
#include "shell.h"

#include "assets.h"
#include "steam_achievements.h"

#include <QDir>
#include <QFutureWatcher>
#include <QtConcurrent>
#include <utility>

namespace xmb {

SteamTrophySource Shell::steamTrophySource() const {
    SteamTrophySource source;
    source.steamRoot = steamRoot_;
    source.steamId64 = steamId_;
    source.cacheDir = dataDirectory_.isEmpty() ? QString() : QDir(dataDirectory_).filePath(QStringLiteral("cache/steam/achievements"));
    source.language = steamLanguageForSystem();
    source.artworkCacheDir = dataDirectory_.isEmpty() ? QString() : QDir(dataDirectory_).filePath(QStringLiteral("cache/steam"));
    for (const auto& game : ownedGames_) if (!game.title.isEmpty()) source.titles.insert(game.appId, game.title);
    for (const auto& game : steamInstalled_.games) if (!game.title.isEmpty()) source.titles.insert(game.appId, game.title);
    return source;
}

void Shell::initSteamTrophies() {
    trophyFetch_ = std::make_unique<SteamAchievementFetch>(steamTrophySource().cacheDir);
    connect(trophyFetch_.get(), &SteamAchievementFetch::appUpdated, this, [this](const QString& appId) { refreshTrophyPage(appId); });
    steamTrophyRefresh_.setSingleShot(true);
    steamTrophyRefresh_.setInterval(1500);
    connect(&steamTrophyRefresh_, &QTimer::timeout, this, [this] { rebuildTrophyPage(); });
    if (qEnvironmentVariableIsSet("XMB_DUMP_ENTRIES") || qEnvironmentVariable("XMB_STEAM_ACTIVITY") == QLatin1String("0") ||
        qEnvironmentVariable("XMB_STEAM_ACHIEVEMENTS") == QLatin1String("0"))
        return;
    steamTrophyPoll_.setInterval(20000);
    connect(&steamTrophyPoll_, &QTimer::timeout, this, [this] { pollSteamTrophies(); });
    steamTrophyPoll_.start();
}

void Shell::requestSteamTrophyArt(const QString& appId) {
    if (!trophyFetch_ || !SteamAchievementFetch::enabled()) return;
    const auto source = steamTrophySource();
    trophyFetch_->fetchRarity({appId});
    const auto set = readSteamAchievementSet(source.steamRoot, source.steamId64, appId, source.cacheDir, source.language);
    QStringList icons;
    for (const auto& a : set.achievements) {
        if (a.hidden && !a.unlocked) continue;   // a hidden trophy's picture would give it away
        const QString file = a.unlocked ? a.icon : a.iconGray;
        if (!file.isEmpty()) icons << file;
    }
    trophyFetch_->fetchIcons(appId, icons);
}

// Data for an app landed. Arrivals come in bursts (one per game when the collection opens), so they are collected and
// the open page is rebuilt once, 1.5 s after the last, and never while a rebuild is still running.
void Shell::refreshTrophyPage(const QString& appId) {
    steamTrophyRefreshApps_.insert(appId);
    steamTrophyRefresh_.start();
}

void Shell::rebuildTrophyPage() {
    if (steamTrophyRefreshing_) { steamTrophyRefresh_.start(); return; }
    const QSet<QString> apps = std::exchange(steamTrophyRefreshApps_, {});
    if (pages_.isEmpty() || apps.isEmpty()) return;
    const Page& top = pages_.last();
    const bool collection = top.trophyKey == QLatin1String("collection");
    QString appId;
    if (!collection && !(isSteamTrophySetKey(top.trophyKey, &appId) && apps.contains(appId))) return;
    if (top.entries.isEmpty()) {   // still filling: try again once it has rows
        steamTrophyRefreshApps_.unite(apps);
        steamTrophyRefresh_.start();
        return;
    }
    const quint64 identity = top.identity;
    const QString key = top.trophyKey;
    const QString hidden = assets_.text("explore_category_psn", "msg_trophy_hidden", tr("Hidden Trophy"));
    steamTrophyRefreshing_ = true;
    auto* watcher = new QFutureWatcher<QVector<Entry>>(this);
    connect(watcher, &QFutureWatcher<QVector<Entry>>::finished, this, [this, watcher, identity] {
        auto rows = watcher->result();
        watcher->deleteLater();
        steamTrophyRefreshing_ = false;
        if (pages_.isEmpty() || pages_.last().identity != identity || rows.isEmpty()) return;
        auto& page = pages_.last();
        const QString selectedId = page.entries.value(page.selection).id;
        page.entries = std::move(rows);
        page.selection = 0;
        for (int i = 0; i < page.entries.size(); ++i)
            if (page.entries[i].id == selectedId) { page.selection = i; break; }
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([root = assets_.hddRoot(), source = steamTrophySource(), key, hidden, collection] {
        return collection ? trophyCollectionRowsAt(root, source) : trophySetRowsAt(root, key, hidden, nullptr, source);
    }));
}

void Shell::pollSteamTrophies() {
    if (steamTrophyPolling_) return;
    const auto source = steamTrophySource();
    if (source.steamRoot.isEmpty() || source.steamId64.isEmpty()) return;
    const bool baseline = steamTrophyBaselineAccount_ != source.steamId64;
    if (baseline) { steamTrophyMtimes_.clear(); steamTrophyUnlocked_.clear(); }
    steamTrophyPolling_ = true;

    struct Unlock { QString appId, game, name; QChar grade; };
    struct Result { QString account; QHash<QString, qint64> mtimes; QHash<QString, QSet<QString>> unlocked; QVector<Unlock> unlocks; };
    auto* watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher] {
        Result result = watcher->result();
        watcher->deleteLater();
        steamTrophyPolling_ = false;
        if (result.account != steamId_) return;   // the account changed while the worker ran
        steamTrophyBaselineAccount_ = result.account;
        steamTrophyMtimes_ = std::move(result.mtimes);
        for (auto it = result.unlocked.begin(); it != result.unlocked.end(); ++it) steamTrophyUnlocked_.insert(it.key(), it.value());
        QSet<QString> touched;
        int shown = 0;
        for (const Unlock& u : result.unlocks) {
            touched.insert(u.appId);
            if (++shown > 5) continue;   // a burst (a save restored, a game re-synced) shows the first five
            const char* grade = u.grade == QLatin1Char('P') ? "platinum" : u.grade == QLatin1Char('G') ? "gold"
                              : u.grade == QLatin1Char('S') ? "silver" : "bronze";
            qInfo().noquote() << "steam trophies: earned" << u.appId << u.name << grade;
            notify(u.name, u.game, QStringLiteral("tex_notification_trophy_") + QLatin1String(grade));
        }
        for (const QString& appId : touched) refreshTrophyPage(appId);
    });
    watcher->setFuture(QtConcurrent::run([source, baseline, known = steamTrophyMtimes_, prior = steamTrophyUnlocked_] {
        Result r;
        r.account = source.steamId64;
        r.mtimes = steamUserStatsFiles(source.steamRoot, source.steamId64);
        for (auto it = r.mtimes.cbegin(); it != r.mtimes.cend(); ++it) {
            if (known.value(it.key(), -1) == it.value()) continue;
            const auto set = readSteamAchievementSet(source.steamRoot, source.steamId64, it.key(), source.cacheDir, source.language);
            QSet<QString> now;
            for (const auto& a : set.achievements) if (a.unlocked) now.insert(a.apiName);
            r.unlocked.insert(it.key(), now);
            if (baseline) continue;
            const QSet<QString> before = prior.value(it.key());
            const QString game = set.gameName.isEmpty() ? source.titles.value(it.key(), it.key()) : set.gameName;
            for (const auto& a : set.achievements)
                if (a.unlocked && !before.contains(a.apiName))
                    r.unlocks.push_back({it.key(), game, a.name.isEmpty() ? a.apiName : a.name, a.grade});
            if (set.complete() && before.size() < set.achievements.size() && now.size() > before.size())
                r.unlocks.push_back({it.key(), game, QObject::tr("Platinum Trophy"), QLatin1Char('P')});
        }
        return r;
    }));
}

} // namespace xmb
